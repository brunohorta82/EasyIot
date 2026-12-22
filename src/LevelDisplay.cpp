#include "LevelDisplay.h"
#if defined(ESP32) && defined(LEVEL_DISPLAY)

#include "DeviceLog.h"
#include "EspNowLevelLink.h"
#include "LittleFS.h"
#include <Adafruit_GFX.h>
#if defined(LEVEL_DISPLAY_WT32_SC01)
#include "DisplayAssets.h"
#include <Adafruit_ST7796S.h>
#else
#include <Adafruit_ST7789.h>
#endif
#include <ArduinoJson.h>
#include <Fonts/FreeSansBold24pt7b.h>
#include <SPI.h>
#include <WiFi.h>
#include <esp_wifi.h>
#include <esp_heap_caps.h>
#include <math.h>
#include <new>
#include <string.h>

// A small board with a screen, showing one tank.
//
// The level arrives over ESP-NOW from the board that measures it (see
// EspNowLevelLink.h). The first sensor heard becomes this display's sensor and
// is remembered across power cuts; any other sensor is ignored from then on, so
// a neighbour's tank cannot take the screen over. Holding BOOT for three seconds
// forgets the sensor, and the next one heard is adopted.
//
// The panels have no font with accents, so the text on them is plain ASCII.

namespace
{
// Where everything goes on one board's screen. The drawing code below knows
// nothing else about the board.
struct Layout
{
    int16_t width, height;
    int16_t tankX, tankY, tankW, tankH, tankR, wall;
    int16_t textX, textW; // the column the text is centred in
    int16_t nameY;
    uint8_t nameSize, nameChars;
    int16_t numberTop, numberH, numberBase;
    uint8_t numberScale;
    int16_t line1Y;
    uint8_t line1Size;
    int16_t line2Y;
    uint8_t line2Size;
};

#if defined(LEVEL_DISPLAY_WT32_SC01)
// Wireless-Tag WT32-SC01: classic ESP32, 3.5" ST7796S, 480x320 held sideways.
// The tank on the left, the numbers beside it. The touch panel is not used.
constexpr int kPinMosi = 13;
constexpr int kPinSclk = 14;
constexpr int kPinCs = 15;
constexpr int kPinDc = 21;
constexpr int kPinRst = 22;
constexpr int kPinBacklight = 23;
constexpr int kPinBoot = 0;
constexpr uint8_t kRotation = 1;
constexpr Layout kLayout = {480, 320, 24, 40, 150, 240, 20, 6, 200, 272, 44, 3, 15, 92, 88, 172, 2, 200, 3, 246, 2};
using Panel = Adafruit_ST7796S;
#else
// Waveshare ESP32-C6-LCD-1.47: ST7789, 172x320 upright. The tank above, the
// numbers under it.
constexpr int kPinMosi = 6;
constexpr int kPinSclk = 7;
constexpr int kPinCs = 14;
constexpr int kPinDc = 15;
constexpr int kPinRst = 21;
constexpr int kPinBacklight = 22;
constexpr int kPinBoot = 9;
constexpr uint8_t kRotation = 0;
constexpr Layout kLayout = {172, 320, 36, 44, 100, 172, 14, 4, 0, 172, 14, 2, 13, 226, 48, 268, 1, 279, 2, 302, 1};
using Panel = Adafruit_ST7789;
#endif

// RGB565.
constexpr uint16_t kBlack = 0x0000;
constexpr uint16_t kWhite = 0xFFFF;
constexpr uint16_t kLime = 0x96A0;   // OnOfre green, #97d700
constexpr uint16_t kOrange = 0xEAC1; // #e8590c
constexpr uint16_t kRed = 0xF800;
constexpr uint16_t kGrey = 0x7BEF;
constexpr uint16_t kDim = 0x39E7;

// A sensor reports every few seconds. Two minutes of silence is not a late
// packet any more: the number on the screen is old and has to look it.
constexpr unsigned long kStaleAfterMs = 120000ul;
constexpr unsigned long kUnpairHoldMs = 3000ul;
// Off the network there is no access point to put this board on the sensor's
// channel, so it looks for it: one channel at a time, long enough on each to
// catch a sensor that reports every five seconds.
constexpr unsigned long kChannelDwellMs = 6500ul;
// A channel that has delivered a few readings is the sensor's, and worth
// waiting on through a long silence: leaving it costs a minute and a half of
// the other channels. One that has delivered a single packet is only a lead.
constexpr unsigned long kChannelLostMs = 180000ul;
constexpr unsigned long kChannelLeadLostMs = 20000ul;
constexpr uint8_t kChannelProvenAfter = 3;
// After a power cut the sensor is almost always where it was: listen there first,
// long enough for three of its reports, before stepping through the others.
constexpr unsigned long kSavedChannelDwellMs = 16000ul;

const char *kStateFile = "/leveldisplay.json";

Panel tft(&SPI, kPinCs, kPinDc, kPinRst);
bool started = false;

// Written by the Wi-Fi task, read by loop().
portMUX_TYPE rxMux = portMUX_INITIALIZER_UNLOCKED;
volatile bool rxPending = false;
EspNowLevelPacket rxPacket;
uint8_t rxMac[6] = {0};
int8_t rxRssi = 0;

bool paired = false;
uint8_t pairedMac[6] = {0};
uint8_t savedChannel = 0; // where the sensor was last heard, kept across power cuts
bool savedChannelTried = false;

// What the screen is showing.
bool hasReading = false;
bool hasLevel = false;
float levelPct = 0;
bool hasDistance = false;
float distanceCm = 0;
int8_t lastRssi = 0;
char sensorName[20] = "";
unsigned long lastRxMs = 0;
bool readingViaCloud = false; // set by the cloud path, once there is one

// What was last drawn, so only what changed is drawn again. A full repaint
// every second flickers visibly on this panel.
int drawnPct = -2;
bool drawnStale = false;
char drawnName[20] = "\x01";
char drawnLine1[24] = "\x01";
char drawnLine2[28] = "\x01";
unsigned long lastTickMs = 0;
unsigned long bootHeldSince = 0;
uint8_t huntChannel = 0;
uint8_t heardHere = 0;      // packets from our sensor since the last channel change
uint8_t claimedChannel = 0; // the channel the sensor says it is on...
uint8_t claimedCount = 0;   // ...and in how many packets in a row
unsigned long lastHopMs = 0;
unsigned long lastHeardMs = 0; // any packet from our sensor, for the channel hunt

void onPacket(const uint8_t *mac, const EspNowLevelPacket &pkt, int8_t rssi)
{
    portENTER_CRITICAL(&rxMux);
    rxPacket = pkt;
    memcpy(rxMac, mac, 6);
    rxRssi = rssi;
    rxPending = true;
    portEXIT_CRITICAL(&rxMux);
}

void savePairing()
{
    JsonDocument doc;
    if (paired)
    {
        char mac[18];
        levelLinkFormatMac(pairedMac, mac, sizeof(mac));
        doc["pm"] = mac;
    }
    if (savedChannel >= 1 && savedChannel <= 13)
        doc["ch"] = savedChannel;
    File f = LittleFS.open(kStateFile, "w");
    if (!f)
        return;
    serializeJson(doc, f);
    f.close();
}

void loadPairing()
{
    File f = LittleFS.open(kStateFile, "r");
    if (!f)
        return;
    JsonDocument doc;
    const DeserializationError err = deserializeJson(doc, f);
    f.close();
    if (err)
        return;
    paired = doc["pm"].is<const char *>() && levelLinkParseMac(doc["pm"].as<const char *>(), pairedMac);
    const int ch = doc["ch"] | 0;
    savedChannel = (ch >= 1 && ch <= 13) ? static_cast<uint8_t>(ch) : 0;
}

// Keeps what the built-in font can draw; a name with accents loses them rather
// than showing as boxes.
void copyAscii(char *out, size_t outLen, const char *in)
{
    size_t n = 0;
    for (; in != nullptr && *in != '\0' && n + 1 < outLen; in++)
    {
        const unsigned char c = static_cast<unsigned char>(*in);
        if (c >= 0x20 && c < 0x7F)
            out[n++] = static_cast<char>(c);
    }
    out[n] = '\0';
}

void centered(const char *text, int16_t y, uint8_t size, uint16_t color)
{
    tft.setFont(nullptr);
    tft.setTextSize(size);
    tft.setTextColor(color);
    const int16_t w = static_cast<int16_t>(strlen(text)) * 6 * size;
    tft.setCursor(kLayout.textX + (kLayout.textW - w) / 2, y);
    tft.print(text);
}

void drawName()
{
    const char *shown = sensorName[0] != '\0' ? sensorName : "TANQUE";
    if (strcmp(shown, drawnName) == 0)
        return;
    strlcpy(drawnName, shown, sizeof(drawnName));
    tft.fillRect(kLayout.textX, kLayout.nameY - 4, kLayout.textW, 8 * kLayout.nameSize + 8, kBlack);
    // A name longer than the column is cut, not shrunk.
    char cut[20];
    strlcpy(cut, shown, static_cast<size_t>(kLayout.nameChars) + 1 < sizeof(cut) ? kLayout.nameChars + 1 : sizeof(cut));
    centered(cut, kLayout.nameY, kLayout.nameSize, kWhite);
}

uint16_t colorFor(int pct, bool stale)
{
    if (stale)
        return kGrey;
    if (pct < 10)
        return kRed;
    if (pct < 25)
        return kOrange;
    return kLime;
}

void drawTank(int pct, bool stale)
{
    const Layout &l = kLayout;
    const int16_t gap = l.wall + 2;
    const int16_t ix = l.tankX + gap;
    const int16_t iy = l.tankY + gap;
    const int16_t iw = l.tankW - 2 * gap;
    const int16_t ih = l.tankH - 2 * gap;
    tft.fillRoundRect(l.tankX, l.tankY, l.tankW, l.tankH, l.tankR, pct < 0 ? kDim : kWhite);
    tft.fillRoundRect(l.tankX + l.wall, l.tankY + l.wall, l.tankW - 2 * l.wall, l.tankH - 2 * l.wall, l.tankR - l.wall, kBlack);
    // Quarter marks beside the tank, so "about half" reads without the number.
    for (int q = 1; q <= 3; q++)
    {
        const int16_t y = iy + ih - (ih * q) / 4;
        tft.drawFastHLine(l.tankX + l.tankW + 5, y, q == 2 ? 10 : 6, kGrey);
    }
    if (pct <= 0)
        return;
    int16_t lh = static_cast<int16_t>(lroundf(ih * pct / 100.0f));
    if (lh < 3)
        lh = 3; // one percent is still water: keep it visible
    const int16_t rMax = l.tankR - gap > 2 ? l.tankR - gap : 2;
    const int16_t r = lh / 2 < rMax ? lh / 2 : rMax;
    tft.fillRoundRect(ix, iy + ih - lh, iw, lh, r, colorFor(pct, stale));
}

void drawNumber(int pct, bool stale)
{
    tft.fillRect(kLayout.textX, kLayout.numberTop, kLayout.textW, kLayout.numberH, kBlack);
    char text[8];
    if (pct < 0)
        strlcpy(text, "--", sizeof(text));
    else
        snprintf(text, sizeof(text), "%d%%", pct);
    tft.setFont(&FreeSansBold24pt7b);
    tft.setTextSize(kLayout.numberScale);
    tft.setTextColor(pct < 0 ? kGrey : (stale ? kGrey : kWhite));
    int16_t x1, y1;
    uint16_t w, h;
    tft.getTextBounds(text, 0, 0, &x1, &y1, &w, &h);
    tft.setCursor(kLayout.textX + (kLayout.textW - static_cast<int16_t>(w)) / 2 - x1, kLayout.numberBase);
    tft.print(text);
    tft.setFont(nullptr);
    tft.setTextSize(1);
}

void drawLines(const char *line1, uint16_t color1, const char *line2, uint16_t color2)
{
    if (strcmp(line1, drawnLine1) != 0)
    {
        strlcpy(drawnLine1, line1, sizeof(drawnLine1));
        tft.fillRect(kLayout.textX, kLayout.line1Y - 1, kLayout.textW, 8 * kLayout.line1Size + 2, kBlack);
        centered(line1, kLayout.line1Y, kLayout.line1Size, color1);
    }
    if (strcmp(line2, drawnLine2) != 0)
    {
        strlcpy(drawnLine2, line2, sizeof(drawnLine2));
        tft.fillRect(kLayout.textX, kLayout.line2Y - 1, kLayout.textW, 8 * kLayout.line2Size + 2, kBlack);
        centered(line2, kLayout.line2Y, kLayout.line2Size, color2);
    }
}

void formatAge(char *out, size_t outLen, unsigned long ms)
{
    const unsigned long s = ms / 1000ul;
    if (s < 60)
        snprintf(out, outLen, "%lu s", s);
    else if (s < 3600)
        snprintf(out, outLen, "%lu min", s / 60);
    else
        snprintf(out, outLen, "%lu h", s / 3600);
}

#if defined(LEVEL_DISPLAY_WT32_SC01)
// ---------------------------------------------------------------------------
// The 480x320 screen, in OnOfre's own look: its logo, its typeface, its green.
// ---------------------------------------------------------------------------
constexpr uint16_t kInk = 0x18C3;       // #1b1b1c, the background
constexpr uint16_t kPanel = 0x2144;     // #262824
constexpr uint16_t kRule = 0x31A5;      // #33352f
constexpr uint16_t kOutline = 0x52C9;   // #55594f
constexpr uint16_t kMuted = 0x9CF2;     // #9a9d93
constexpr uint16_t kSoft = 0xCE78;      // #c9ccc2
constexpr uint16_t kLimeLight = 0xC789; // #c5f04a, the water's surface

char wideHeader[40] = "\x01";
char wideName[24] = "\x01";
char wideCard1[16] = "\x01";
char wideCard2[24] = "\x01";
bool wideStaticDrawn = false;

// The fonts are Latin-1; the text here and the sensor's name are UTF-8.
void toLatin1(char *out, size_t outLen, const char *in)
{
    size_t n = 0;
    while (in != nullptr && *in != '\0' && n + 1 < outLen)
    {
        const unsigned char c = static_cast<unsigned char>(*in++);
        if (c < 0x80)
        {
            out[n++] = static_cast<char>(c);
        }
        else if ((c == 0xC2 || c == 0xC3) && (static_cast<unsigned char>(*in) & 0xC0) == 0x80)
        {
            const unsigned char d = static_cast<unsigned char>(*in++);
            out[n++] = static_cast<char>(c == 0xC2 ? d : d + 0x40);
        }
        else
        {
            // Outside Latin-1: skip the rest of the sequence rather than print noise.
            while ((static_cast<unsigned char>(*in) & 0xC0) == 0x80)
                in++;
        }
    }
    out[n] = '\0';
}

int16_t textWidth(Adafruit_GFX &g, const GFXfont *font, const char *latin1)
{
    g.setFont(font);
    g.setTextSize(1);
    int16_t x1, y1;
    uint16_t w, h;
    g.getTextBounds(latin1, 0, 0, &x1, &y1, &w, &h);
    return static_cast<int16_t>(w) + x1;
}

// Draws UTF-8 text with its baseline at y. align: 0 left of x, 1 right-aligned to x.
int16_t drawText(Adafruit_GFX &g, const GFXfont *font, int16_t x, int16_t y, const char *utf8, uint16_t color,
                 uint8_t align = 0)
{
    char text[48];
    toLatin1(text, sizeof(text), utf8);
    const int16_t w = textWidth(g, font, text);
    g.setTextColor(color);
    g.setCursor(align == 1 ? x - w : x, y);
    g.print(text);
    g.setFont(nullptr);
    return w;
}

int16_t drawText(const GFXfont *font, int16_t x, int16_t y, const char *utf8, uint16_t color, uint8_t align = 0)
{
    return drawText(tft, font, x, y, utf8, color, align);
}

// Clearing a region and drawing into it straight on the glass shows the blank
// for a moment, and a value that changes every second blinks every second. So a
// region is drawn off screen and sent to the panel in one go: the old pixels
// are replaced by the new ones with nothing in between. If the memory is not
// there, it falls back to drawing in place, blinking but correct.
template <typename Draw>
void paintRegion(int16_t x, int16_t y, int16_t w, int16_t h, uint16_t bg, Draw draw)
{
    GFXcanvas16 *canvas = new (std::nothrow) GFXcanvas16(w, h);
    if (canvas != nullptr && canvas->getBuffer() != nullptr)
    {
        canvas->fillScreen(bg);
        draw(*canvas, x, y);
        tft.drawRGBBitmap(x, y, canvas->getBuffer(), w, h);
        delete canvas;
        return;
    }
    delete canvas;
#ifdef LEVEL_DISPLAY_SERIAL_TEST
    Serial.printf("ecra: sem memoria para %dx%d, maior bloco %u\n", w, h,
                  static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
#endif
    tft.fillRect(x, y, w, h, bg);
    draw(tft, 0, 0);
}

void wideStatic()
{
    tft.fillScreen(kInk);
    tft.drawBitmap(20, 13, kLogoMark, kLogoW, kLogoH, kLime);
    tft.drawBitmap(20, 13, kLogoWord, kLogoW, kLogoH, kWhite);
    tft.drawFastHLine(0, 56, 480, kRule);
    // Quarter marks beside the tank.
    for (int q = 1; q <= 3; q++)
        tft.fillRect(182, 290 - (194 * q) / 4, q == 2 ? 14 : 8, 2, kMuted);
    tft.fillRoundRect(214, 222, 118, 76, 12, kPanel);
    tft.fillRoundRect(344, 222, 114, 76, 12, kPanel);
    wideStaticDrawn = true;
}

// The water, inside a tank drawn once. Its top is flat, so a new level only
// paints the band between the old surface and the new one; the whole tank is
// drawn again only when its colour changes or the water is too low for that.
constexpr int16_t kWaterX = 34;
constexpr int16_t kWaterW = 134;
constexpr int16_t kWaterBottom = 290;
constexpr int16_t kWaterMax = 194;
constexpr int16_t kWaterRadius = 15;
constexpr int16_t kSurface = 6;
int16_t drawnWater = -1; // height of the water on the glass, -1 for a fresh tank
uint16_t drawnWaterColor = 0;
bool drawnSurface = false;

void wideTank(int pct, bool stale)
{
    int16_t lh = 0;
    if (pct > 0)
    {
        lh = static_cast<int16_t>(lroundf(kWaterMax * pct / 100.0f));
        if (lh < 8)
            lh = 8; // one percent is still water: keep it visible
    }
    const uint16_t water = stale ? kMuted : (pct < 10 ? kRed : (pct < 25 ? kOrange : kLime));
    const bool surface = !stale && pct >= 25 && lh > 14;

    const bool canStep = drawnWater >= 0 && water == drawnWaterColor && surface == drawnSurface &&
                         lh > kWaterRadius && drawnWater > kWaterRadius;
    if (canStep)
    {
        if (lh == drawnWater)
            return;
        const int16_t newTop = kWaterBottom - lh;
        const int16_t oldTop = kWaterBottom - drawnWater;
        if (lh > drawnWater)
            tft.fillRect(kWaterX, newTop, kWaterW, oldTop - newTop + (surface ? kSurface : 0), water);
        else
            tft.fillRect(kWaterX, oldTop, kWaterW, newTop - oldTop, kPanel);
        if (surface)
            tft.fillRect(kWaterX, newTop, kWaterW, kSurface, kLimeLight);
        drawnWater = lh;
        return;
    }

    tft.fillRoundRect(26, 76, 150, 222, 22, pct < 0 ? kRule : kOutline);
    tft.fillRoundRect(29, 79, 144, 216, 19, kPanel);
    drawnWater = lh;
    drawnWaterColor = water;
    drawnSurface = surface;
    if (lh == 0)
        return;
    const int16_t top = kWaterBottom - lh;
    const int16_t r = lh / 2 < kWaterRadius ? lh / 2 : kWaterRadius;
    tft.fillRoundRect(kWaterX, top, kWaterW, lh, r, water);
    if (lh > kWaterRadius)
        tft.fillRect(kWaterX, top, kWaterW, r, water); // square the top: it is the surface
    if (surface)
        tft.fillRect(kWaterX, top, kWaterW, kSurface, kLimeLight);
}

void wideNumber(int pct, bool stale)
{
    char text[8];
    if (pct < 0)
        strlcpy(text, "--", sizeof(text));
    else
        snprintf(text, sizeof(text), "%d", pct);
    const uint16_t ink = (pct < 0 || stale) ? kMuted : kWhite;
    paintRegion(206, 104, 268, 104, kInk, [&](Adafruit_GFX &g, int16_t ox, int16_t oy) {
        const int16_t w = drawText(g, &kFontNumber, 210 - ox, 196 - oy, text, ink);
        if (pct >= 0)
            drawText(g, &kFontPercent, 210 - ox + w + 10, 196 - oy, "%", stale ? kMuted : kLime);
    });
}

// A card's value: a number in the heavy face and its unit in the small one.
// The label changes rarely and is drawn on its own; the value is the part that
// ticks, so only its strip is repainted.
void wideCardValue(int16_t x, int16_t w, char *drawn, size_t drawnLen, const char *label, const char *value, const char *unit)
{
    char key[40];
    snprintf(key, sizeof(key), "%s|%s|%s", label, value, unit);
    if (strncmp(key, drawn, drawnLen - 1) == 0)
        return;
    const char *bar = strchr(drawn, '|');
    const size_t oldLabelLen = bar != nullptr ? static_cast<size_t>(bar - drawn) : 0;
    const bool labelChanged = bar == nullptr || oldLabelLen != strlen(label) || strncmp(drawn, label, oldLabelLen) != 0;
    strlcpy(drawn, key, drawnLen);
    if (labelChanged)
        paintRegion(x + 8, 230, w - 16, 22, kPanel, [&](Adafruit_GFX &g, int16_t ox, int16_t oy) {
            drawText(g, &kFontSmall, x + 14 - ox, 247 - oy, label, kMuted);
        });
    paintRegion(x + 8, 256, w - 16, 36, kPanel, [&](Adafruit_GFX &g, int16_t ox, int16_t oy) {
        const int16_t vw = drawText(g, &kFontValue, x + 14 - ox, 284 - oy, value, kWhite);
        drawText(g, &kFontSmall, x + 14 - ox + vw + 6, 284 - oy, unit, kSoft);
    });
}

void formatAgeParts(char *value, size_t valueLen, const char **unit, unsigned long ms)
{
    const unsigned long s = ms / 1000ul;
    if (s < 60)
    {
        snprintf(value, valueLen, "%lu", s);
        *unit = "s";
    }
    else if (s < 3600)
    {
        snprintf(value, valueLen, "%lu", s / 60);
        *unit = "min";
    }
    else
    {
        snprintf(value, valueLen, "%lu", s / 3600);
        *unit = "h";
    }
}

void renderWide()
{
    if (!wideStaticDrawn)
        wideStatic();
    const unsigned long now = millis();
    const bool stale = hasReading && (now - lastRxMs > kStaleAfterMs);
    const int pct = (hasReading && hasLevel) ? static_cast<int>(lroundf(constrain(levelPct, 0.0f, 100.0f))) : -1;

    if (pct != drawnPct || stale != drawnStale)
    {
        wideTank(pct, stale);
        wideNumber(pct, stale);
        drawnPct = pct;
        drawnStale = stale;
    }

    char ageValue[8] = "--";
    const char *ageUnit = "";
    if (hasReading)
        formatAgeParts(ageValue, sizeof(ageValue), &ageUnit, now - lastRxMs);

    // Top right: how the reading is arriving, and whether it still is.
    char header[40];
    uint16_t dot = kMuted;
    if (!hasReading)
        strlcpy(header, paired ? "à espera do sensor" : "à procura de um sensor", sizeof(header));
    else if (stale)
    {
        snprintf(header, sizeof(header), "sem sinal há %s %s", ageValue, ageUnit);
        dot = kOrange;
    }
    else
    {
        // Where the reading came from: LOCAL straight from the sensor over the air,
        // CLOUDIO through the internet (not wired yet: every reading today is local).
        strlcpy(header, readingViaCloud ? "CLOUDIO" : "LOCAL", sizeof(header));
        dot = kLime;
    }
    if (strcmp(header, wideHeader) != 0)
    {
        strlcpy(wideHeader, header, sizeof(wideHeader));
        char latin[40];
        toLatin1(latin, sizeof(latin), header);
        const int16_t w = textWidth(tft, &kFontSmall, latin);
        paintRegion(200, 12, 280, 34, kInk, [&](Adafruit_GFX &g, int16_t ox, int16_t oy) {
            drawText(g, &kFontSmall, 462 - ox, 35 - oy, header, stale ? kOrange : kSoft, 1);
            g.fillCircle(462 - w - 12 - ox, 30 - oy, 5, dot);
        });
    }

    const char *name = sensorName[0] != '\0' ? sensorName : "Tanque";
    if (strcmp(name, wideName) != 0)
    {
        strlcpy(wideName, name, sizeof(wideName));
        paintRegion(206, 72, 268, 30, kInk, [&](Adafruit_GFX &g, int16_t ox, int16_t oy) {
            drawText(g, &kFontText, 214 - ox, 94 - oy, name, kSoft);
        });
    }

    char distance[12] = "--";
    if (hasReading && hasDistance)
    {
        snprintf(distance, sizeof(distance), "%.1f", distanceCm);
        for (char *c = distance; *c != '\0'; c++)
            if (*c == '.')
                *c = ','; // Portuguese decimal comma
    }
    wideCardValue(214, 118, wideCard1, sizeof(wideCard1), "Até à água", distance, hasReading && hasDistance ? "cm" : "");

    // The signal strength where the radio reports it; otherwise the reading's age.
    if (hasReading && !stale && lastRssi != 0)
    {
        char rssi[8];
        snprintf(rssi, sizeof(rssi), "%d", lastRssi);
        wideCardValue(344, 114, wideCard2, sizeof(wideCard2), "Sinal", rssi, "dBm");
    }
    else
    {
        wideCardValue(344, 114, wideCard2, sizeof(wideCard2), "Última leitura", ageValue, ageUnit);
    }
}
#endif

void render()
{
#if defined(LEVEL_DISPLAY_WT32_SC01)
    renderWide();
    return;
#endif
    const unsigned long now = millis();
    const bool stale = hasReading && (now - lastRxMs > kStaleAfterMs);
    const int pct = (hasReading && hasLevel) ? static_cast<int>(lroundf(constrain(levelPct, 0.0f, 100.0f))) : -1;

    drawName();
    if (pct != drawnPct || stale != drawnStale)
    {
        drawTank(pct, stale);
        drawNumber(pct, stale);
        drawnPct = pct;
        drawnStale = stale;
    }

    char line1[24];
    char line2[28];
    if (!hasReading)
    {
        strlcpy(line1, paired ? "sem sinal" : "a aguardar", sizeof(line1));
        strlcpy(line2, WiFi.status() == WL_CONNECTED ? "sensor nao ouvido" : "sem Wi-Fi", sizeof(line2));
        drawLines(line1, kGrey, line2, kGrey);
        return;
    }
    char age[12];
    formatAge(age, sizeof(age), now - lastRxMs);
    if (stale)
    {
        snprintf(line1, sizeof(line1), "ha %s", age);
        strlcpy(line2, "sem sinal do sensor", sizeof(line2));
        drawLines(line1, kOrange, line2, kOrange);
        return;
    }
    if (!hasLevel)
        strlcpy(line1, "sem escala", sizeof(line1)); // the sensor has no empty/full set
    else if (hasDistance)
        snprintf(line1, sizeof(line1), "%.1f cm", distanceCm);
    else
        line1[0] = '\0';
    if (lastRssi != 0)
        snprintf(line2, sizeof(line2), "%s %d dBm  %s", readingViaCloud ? "CLOUDIO" : "LOCAL", lastRssi, age);
    else
        snprintf(line2, sizeof(line2), "%s  %s", readingViaCloud ? "CLOUDIO" : "LOCAL", age);
    drawLines(line1, kGrey, line2, kGrey);
}

void accept(const EspNowLevelPacket &pkt, int8_t rssi)
{
    hasReading = true;
    hasLevel = (pkt.flags & kLevelFlagHasLevel) != 0 && !isnan(pkt.levelPct);
    levelPct = hasLevel ? pkt.levelPct : 0;
    hasDistance = (pkt.flags & kLevelFlagHasDistance) != 0 && !isnan(pkt.distanceCm);
    distanceCm = hasDistance ? pkt.distanceCm : 0;
    lastRssi = rssi;
#if defined(LEVEL_DISPLAY_WT32_SC01)
    strlcpy(sensorName, pkt.name, sizeof(sensorName)); // UTF-8; this screen has the accents
#else
    copyAscii(sensorName, sizeof(sensorName), pkt.name);
#endif
    lastRxMs = millis();
}

void takePacket()
{
    EspNowLevelPacket pkt;
    uint8_t mac[6];
    int8_t rssi;
    portENTER_CRITICAL(&rxMux);
    const bool pending = rxPending;
    if (pending)
    {
        pkt = rxPacket;
        memcpy(mac, rxMac, 6);
        rssi = rxRssi;
        rxPending = false;
    }
    portEXIT_CRITICAL(&rxMux);
    if (!pending)
        return;

    if (!paired)
    {
        memcpy(pairedMac, mac, 6);
        paired = true;
        savePairing();
        char text[18];
        levelLinkFormatMac(mac, text, sizeof(text));
        deviceLog("ecra: sensor adotado %s", text);
    }
    else if (memcmp(pairedMac, mac, 6) != 0)
    {
        return; // somebody else's tank
    }
    lastHeardMs = millis();
    if (heardHere < 255)
        heardHere++;
    // Neighbouring channels overlap, so the sensor can be heard one channel off,
    // with more packets lost. Move to the channel it says it is on -- but only
    // once two packets in a row agree: a single one can be wrong (seen on the
    // bench: one packet naming a channel the sensor was not on left the display
    // listening to nothing). And only off the network; joined to an access
    // point the channel is not ours to change.
    if (pkt.channel >= 1 && pkt.channel <= 13)
    {
        claimedCount = (pkt.channel == claimedChannel) ? static_cast<uint8_t>(claimedCount < 255 ? claimedCount + 1 : 255) : 1;
        claimedChannel = pkt.channel;
    }
#ifdef LEVEL_DISPLAY_SERIAL_TEST
    Serial.printf("ecra: ouvido no canal %d, sensor diz %u\n", WiFi.channel(), pkt.channel);
#endif
    if (WiFi.status() != WL_CONNECTED && claimedCount >= 2 &&
        claimedChannel != static_cast<uint8_t>(WiFi.channel()))
    {
        esp_wifi_set_channel(claimedChannel, WIFI_SECOND_CHAN_NONE);
        huntChannel = claimedChannel;
        heardHere = 0;
    }
    // A channel that keeps delivering is worth remembering. Written only when it
    // changes, so the flash sees one write per move, not one per reading.
    const uint8_t here = static_cast<uint8_t>(WiFi.channel());
    if (WiFi.status() != WL_CONNECTED && heardHere >= kChannelProvenAfter && here >= 1 && here <= 13 &&
        here != savedChannel)
    {
        savedChannel = here;
        savePairing();
        deviceLog("ecra: canal do sensor %u guardado", static_cast<unsigned>(here));
#ifdef LEVEL_DISPLAY_SERIAL_TEST
        Serial.printf("ecra: canal %u guardado\n", static_cast<unsigned>(here));
#endif
    }
    accept(pkt, rssi);
#ifdef LEVEL_DISPLAY_SERIAL_TEST
    Serial.printf("ecra: rx seq=%u nivel=%.1f dist=%.1f rssi=%d canal=%d\n", pkt.seq, pkt.levelPct,
                  pkt.distanceCm, rssi, WiFi.channel());
#endif
}

// Joined to an access point, the radio is on that network's channel and so is a
// sensor on the same network: nothing to do. Otherwise step through the
// channels until the sensor is heard, and stay there while it keeps talking.
void huntForSensor()
{
    if (WiFi.status() == WL_CONNECTED || WiFi.getMode() == WIFI_OFF)
        return;
    const unsigned long now = millis();
    // Off the network the radio also serves the set-up access point, and Wi-Fi
    // scans for its network list leave it on whatever channel they ended on.
    // Seen on the bench: tuned to the sensor's channel, back on another a moment
    // later. So put it back, at most once a second.
    static unsigned long lastAssertMs = 0;
    if (huntChannel >= 1 && huntChannel <= 13 && WiFi.channel() != huntChannel && now - lastAssertMs >= 1000ul)
    {
        lastAssertMs = now;
        esp_wifi_set_channel(huntChannel, WIFI_SECOND_CHAN_NONE);
    }
    const unsigned long patience = heardHere >= kChannelProvenAfter ? kChannelLostMs : kChannelLeadLostMs;
    if (lastHeardMs != 0 && now - lastHeardMs < patience)
        return;
    if (!savedChannelTried && savedChannel >= 1 && savedChannel <= 13)
    {
        savedChannelTried = true;
        if (esp_wifi_set_channel(savedChannel, WIFI_SECOND_CHAN_NONE) == ESP_OK)
        {
            huntChannel = savedChannel;
            // Counted as a hop that started later, so this one lasts longer.
            lastHopMs = now + (kSavedChannelDwellMs - kChannelDwellMs);
            heardHere = 0;
#ifdef LEVEL_DISPLAY_SERIAL_TEST
            Serial.printf("ecra: a comecar no canal guardado %u\n", savedChannel);
#endif
            return;
        }
        // The driver refuses while it is still starting up. Try the saved
        // channel again on the next pass rather than start the round without it.
        savedChannelTried = false;
        return;
    }
    if (lastHopMs != 0 && static_cast<long>(now - lastHopMs) < static_cast<long>(kChannelDwellMs))
        return;
    huntChannel = static_cast<uint8_t>(huntChannel % 13 + 1);
    // Refused while the driver is busy scanning or connecting; the next hop tries again.
    esp_wifi_set_channel(huntChannel, WIFI_SECOND_CHAN_NONE);
    lastHopMs = now;
    heardHere = 0;
#ifdef LEVEL_DISPLAY_SERIAL_TEST
    Serial.printf("ecra: a procurar no canal %u\n", huntChannel);
#endif
}

void forgetSensor()
{
    paired = false;
    memset(pairedMac, 0, sizeof(pairedMac));
    savedChannel = 0;
    hasReading = false;
    sensorName[0] = '\0';
    savePairing();
    deviceLog("ecra: sensor esquecido");
}

void watchBootButton()
{
    if (digitalRead(kPinBoot) == HIGH)
    {
        bootHeldSince = 0;
        return;
    }
    const unsigned long now = millis();
    if (bootHeldSince == 0)
    {
        bootHeldSince = now;
        return;
    }
    if (paired && now - bootHeldSince >= kUnpairHoldMs)
    {
        forgetSensor();
        bootHeldSince = now; // one forget per hold
    }
}

#ifdef LEVEL_DISPLAY_SERIAL_TEST
// Bench aid: "level 63 34.2" on the serial port draws 63 % and 34.2 cm, so the
// screen can be checked with no sensor in range. It does not pair with anything.
void serialTest()
{
    static char line[32];
    static size_t len = 0;
    while (Serial.available())
    {
        const char c = static_cast<char>(Serial.read());
        if (c != '\n' && c != '\r')
        {
            if (len + 1 < sizeof(line))
                line[len++] = c;
            continue;
        }
        line[len] = '\0';
        len = 0;
        // "esquecer" does what holding BOOT does, for boards with no BOOT button
        // (the WT32-SC01 has only reset).
        if (strcmp(line, "esquecer") == 0)
        {
            forgetSensor();
            continue;
        }
        float pct = 0, cm = 0;
        const int got = sscanf(line, "level %f %f", &pct, &cm);
        if (got < 1)
            continue;
        EspNowLevelPacket pkt;
        memset(&pkt, 0, sizeof(pkt));
        pkt.flags = kLevelFlagHasLevel | (got == 2 ? kLevelFlagHasDistance : 0);
        pkt.levelPct = pct;
        pkt.distanceCm = cm;
        strlcpy(pkt.name, "TESTE", sizeof(pkt.name));
        accept(pkt, 0);
        Serial.printf("ecra: teste %.0f %% (maior bloco livre %u)\n", pct,
                      static_cast<unsigned>(heap_caps_get_largest_free_block(MALLOC_CAP_8BIT)));
    }
}
#endif
} // namespace

void levelDisplaySetup()
{
#if defined(LEVEL_DISPLAY_SERIAL_TEST) && !defined(DEBUG_ONOFRE)
    // A release build never opens the serial port; the bench command needs it.
    Serial.begin(115200);
#endif
    pinMode(kPinBoot, INPUT_PULLUP);
    pinMode(kPinBacklight, OUTPUT);
    digitalWrite(kPinBacklight, LOW);

    SPI.begin(kPinSclk, -1, kPinMosi, kPinCs);
#if defined(LEVEL_DISPLAY_WT32_SC01)
    tft.init(320, 480, 0, 0, ST7796S_BGR);
    // Adafruit's ST7796S driver assumes panels that need inverting and swaps the
    // two commands to suit; this one does not, and came up as a negative (white
    // background, the green showing as violet). invertDisplay(true) here sends
    // INVOFF, which is what this glass wants.
    tft.invertDisplay(true);
#else
    tft.init(kLayout.width, kLayout.height);
#endif
    tft.setSPISpeed(40000000);
    tft.setRotation(kRotation);
    tft.fillScreen(kBlack);
    digitalWrite(kPinBacklight, HIGH); // only once there is something to show
    started = true;

    loadPairing();
#ifdef LEVEL_DISPLAY_SERIAL_TEST
    Serial.printf("ecra: arranque, sensor %s, canal guardado %u\n", paired ? "conhecido" : "por adotar",
                  static_cast<unsigned>(savedChannel));
#endif
    levelLinkOnPacket(onPacket);
    render();
    deviceLog("ecra: pronto%s", paired ? ", sensor conhecido" : ", sem sensor");
}

void levelDisplayLoop()
{
    if (!started)
        return;
    // The radio comes up after setup(), so this keeps trying until it sticks.
    const bool linkUp = levelLinkBegin();
    takePacket();
    if (linkUp)
        huntForSensor();
    watchBootButton();
#ifdef LEVEL_DISPLAY_SERIAL_TEST
    serialTest();
#endif
    const unsigned long now = millis();
    if (now - lastTickMs < 1000ul && drawnPct != -2)
    {
        // Between ticks only a new reading is worth a redraw.
        const int pct = (hasReading && hasLevel) ? static_cast<int>(lroundf(constrain(levelPct, 0.0f, 100.0f))) : -1;
        if (pct == drawnPct)
            return;
    }
    lastTickMs = now;
    render();
}

#endif
