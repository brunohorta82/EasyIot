// Host test for the strip types, colour orders and white channel (include/LedStripTypes.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -fsanitize=address,undefined -I include tools/test_led_types.cpp -o t && ./t
#include "LedStripTypes.h"
#include <map>
#include <stdio.h>
#include <string>
#include <vector>

static int failures = 0;
#define CHECK(cond)                                                       \
    do                                                                    \
    {                                                                     \
        if (!(cond))                                                      \
        {                                                                 \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

// Stand-in for an ArduinoJson document: `doc[key] | fallback` gives the stored
// number, or the fallback when the key is missing, as ArduinoJson does.
// Arrays ("p2") index the same way: a missing key or index gives the fallback.
struct FakeValue
{
    bool present;
    int value;
    const std::vector<int> *array;
    int operator|(int fallback) const { return present ? value : fallback; }
    FakeValue operator[](int i) const
    {
        if (!array || i < 0 || i >= (int)array->size()) return FakeValue{false, 0, nullptr};
        return FakeValue{true, (*array)[i], nullptr};
    }
};
struct FakeDoc
{
    std::map<std::string, int> keys;
    std::map<std::string, std::vector<int> > arrays;
    FakeValue operator[](const char *k) const
    {
        std::map<std::string, std::vector<int> >::const_iterator a = arrays.find(k);
        if (a != arrays.end()) return FakeValue{false, 0, &a->second};
        std::map<std::string, int>::const_iterator it = keys.find(k);
        return it == keys.end() ? FakeValue{false, 0, nullptr} : FakeValue{true, it->second, nullptr};
    }
};

static void testOldConfigDefaults()
{
    // /led.json as 9.225-9.249 wrote it: "co" present, no "ty", "wm" or "wh".
    FakeDoc old;
    old.keys["co"] = 0;
    old.keys["n"] = 60;
    ledtype::Hardware h = ledtype::readHardware(old);
    CHECK(h.type == ledtype::WS2812B);
    CHECK(h.order == ledtype::GRB);
    CHECK(h.whiteMode == ledtype::W_NONE);
    CHECK(h.white == 0);
    CHECK(!ledtype::isRgbw(h.type));

    // An old strip someone set to BGR keeps BGR.
    old.keys["co"] = 5;
    CHECK(ledtype::readHardware(old).order == ledtype::BGR);

    // A file with nothing in it at all (written before "co" existed).
    FakeDoc empty;
    h = ledtype::readHardware(empty);
    CHECK(h.type == ledtype::WS2812B && h.order == ledtype::GRB && h.whiteMode == 0 && h.white == 0);

    // Values a newer firmware might write, or garbage: back to the old behaviour.
    FakeDoc bad;
    bad.keys["ty"] = 200;
    bad.keys["co"] = 9;
    bad.keys["wm"] = -1;
    bad.keys["wh"] = 999;
    h = ledtype::readHardware(bad);
    CHECK(h.type == ledtype::WS2812B);
    CHECK(h.order == ledtype::GRB);
    CHECK(h.whiteMode == ledtype::W_NONE);
    CHECK(h.white == 255);

    // A new file round-trips.
    FakeDoc fresh;
    fresh.keys["ty"] = ledtype::SK6812_RGBW;
    fresh.keys["co"] = ledtype::RGB;
    fresh.keys["wm"] = ledtype::W_ACCURATE;
    fresh.keys["wh"] = 120;
    h = ledtype::readHardware(fresh);
    CHECK(h.type == ledtype::SK6812_RGBW && h.order == ledtype::RGB && h.whiteMode == ledtype::W_ACCURATE && h.white == 120);
}

static void testTypes()
{
    // The stored indices never move.
    CHECK(ledtype::WS2812B == 0);
    CHECK(ledtype::WS2811_400K == 1);
    CHECK(ledtype::SK6812_RGB == 2);
    CHECK(ledtype::GS8208 == 3);
    CHECK(ledtype::TM1914 == 4);
    CHECK(ledtype::SK6812_RGBW == 5);
    CHECK(ledtype::WS2814_RGBW == 6);
    CHECK(ledtype::TM1814_RGBW == 7);
    CHECK(ledtype::UCS8904_RGBW == 8);
    // Part 3 (clocked) and part 4 (PWM), appended.
    CHECK(ledtype::APA102 == 9);
    CHECK(ledtype::WS2801 == 10);
    CHECK(ledtype::LPD8806 == 11);
    CHECK(ledtype::LPD6803 == 12);
    CHECK(ledtype::P9813 == 13);
    CHECK(ledtype::PWM_1CH == 14);
    CHECK(ledtype::PWM_CCT == 15);
    CHECK(ledtype::PWM_RGB == 16);
    CHECK(ledtype::PWM_RGBW == 17);
    CHECK(ledtype::PWM_RGBWW == 18);
    CHECK(ledtype::TYPE_COUNT == 19);

    for (int i = 0; i < ledtype::TYPE_COUNT; i++)
    {
        CHECK(ledtype::parseType(ledtype::kTypes[i].key) == i);
        CHECK(ledtype::parseType(ledtype::kTypes[i].label) == i);
        char num[4];
        snprintf(num, sizeof(num), "%d", i);
        CHECK(ledtype::parseType(num) == i);
        CHECK(ledtype::isRgbw((uint8_t)i) == ((i >= ledtype::SK6812_RGBW && i <= ledtype::UCS8904_RGBW) || i == ledtype::PWM_RGBW));
        CHECK(ledtype::kTypes[i].bits == (i == ledtype::UCS8904_RGBW ? 16 : i == ledtype::LPD8806 ? 7 : i == ledtype::LPD6803 ? 5 : 8));
        CHECK(ledtype::kTypes[i].orderHint < ledtype::ORDER_COUNT);
        // Kind and pin count.
        const uint8_t k = ledtype::kindOf((uint8_t)i);
        CHECK(k == (i < ledtype::APA102 ? ledtype::K_ONEWIRE : i < ledtype::PWM_1CH ? ledtype::K_CLOCKED : ledtype::K_PWM));
        CHECK(ledtype::pinCount((uint8_t)i) == (k == ledtype::K_ONEWIRE ? 1 : k == ledtype::K_CLOCKED ? 2 : i - ledtype::PWM_1CH + 1));
        CHECK(ledtype::pinCount((uint8_t)i) <= ledtype::MAX_PINS);
        CHECK(ledtype::hasWhite((uint8_t)i) == (ledtype::isRgbw((uint8_t)i) || i == ledtype::PWM_RGBWW));
        CHECK(ledtype::hasCct((uint8_t)i) == (i == ledtype::PWM_CCT || i == ledtype::PWM_RGBWW));
    }
    // Home Assistant colour modes.
    CHECK(strcmp(ledtype::colorMode(ledtype::WS2812B), "rgb") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::SK6812_RGBW), "rgbw") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::APA102), "rgb") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::P9813), "rgb") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::PWM_1CH), "brightness") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::PWM_CCT), "color_temp") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::PWM_RGB), "rgb") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::PWM_RGBW), "rgbw") == 0);
    CHECK(strcmp(ledtype::colorMode(ledtype::PWM_RGBWW), "rgbww") == 0);
    // Wire orders the clocked chips usually want.
    CHECK(ledtype::kTypes[ledtype::APA102].orderHint == ledtype::BGR);
    CHECK(ledtype::kTypes[ledtype::WS2801].orderHint == ledtype::RGB);
    CHECK(ledtype::kTypes[ledtype::P9813].orderHint == ledtype::BGR);
    CHECK(ledtype::parseType("APA102") == ledtype::APA102);
    CHECK(ledtype::parseType("sk9822") == ledtype::APA102);
    CHECK(ledtype::parseType("ws2801") == ledtype::WS2801);
    CHECK(ledtype::parseType("PWM_RGBWW") == ledtype::PWM_RGBWW);
    CHECK(ledtype::parseType("CCT") == ledtype::PWM_CCT);
    CHECK(ledtype::parseType("9") == ledtype::APA102);
    CHECK(ledtype::parseType("18") == ledtype::PWM_RGBWW);
    CHECK(ledtype::parseType("19") == -1);
    CHECK(ledtype::parseType("sk6812_rgbw") == ledtype::SK6812_RGBW);
    CHECK(ledtype::parseType("WS2813") == ledtype::WS2812B);
    CHECK(ledtype::parseType("WS2815") == ledtype::WS2812B);
    CHECK(ledtype::parseType("WS2814_RGBWW") == ledtype::WS2814_RGBW);
    CHECK(ledtype::parseType("SK6812") == ledtype::SK6812_RGB);
    CHECK(ledtype::parseType("APA104") == -1);
    CHECK(ledtype::parseType("12a") == -1);
    CHECK(ledtype::parseType("99999") == -1);
    CHECK(ledtype::parseType("") == -1);
    CHECK(ledtype::parseType(nullptr) == -1);
    CHECK(ledtype::typeOrDefault(-1) == ledtype::WS2812B);
    CHECK(ledtype::typeOrDefault(ledtype::TYPE_COUNT) == ledtype::WS2812B);
    CHECK(!ledtype::isRgbw(200));

    CHECK(ledtype::kTypes[ledtype::WS2811_400K].timing == ledtype::T_400K);
    CHECK(ledtype::kTypes[ledtype::TM1814_RGBW].timing == ledtype::T_TM1814);
    CHECK(ledtype::kTypes[ledtype::TM1914].timing == ledtype::T_TM1914);
    CHECK(ledtype::kTypes[ledtype::WS2814_RGBW].timing == ledtype::T_WS2805);
}

static void testOrders()
{
    const char *names[] = {"GRB", "RGB", "BRG", "RBG", "GBR", "BGR"};
    for (int i = 0; i < 6; i++)
    {
        CHECK(ledtype::parseOrder(names[i]) == i);
        char num[2] = {(char)('0' + i), 0};
        CHECK(ledtype::parseOrder(num) == i);
    }
    CHECK(ledtype::parseOrder("brg") == ledtype::BRG);
    CHECK(ledtype::parseOrder("6") == -1);
    CHECK(ledtype::parseOrder("GRBW") == -1);
    CHECK(ledtype::parseOrder(nullptr) == -1);

    // The name is the wire order: red 1, green 2, blue 3.
    const uint8_t expect[6][3] = {{2, 1, 3}, {1, 2, 3}, {3, 1, 2}, {1, 3, 2}, {2, 3, 1}, {3, 2, 1}};
    for (int o = 0; o < 6; o++)
    {
        uint8_t w[3];
        ledtype::toWire((uint8_t)o, 1, 2, 3, w);
        CHECK(w[0] == expect[o][0] && w[1] == expect[o][1] && w[2] == expect[o][2]);
        // Every order is a permutation, so nothing is lost or doubled.
        CHECK(w[0] + w[1] + w[2] == 6 && w[0] != w[1] && w[1] != w[2] && w[0] != w[2]);
    }
    // An unknown order drives as GRB, like a strip with no order saved.
    uint8_t w[3];
    ledtype::toWire(42, 1, 2, 3, w);
    CHECK(w[0] == 2 && w[1] == 1 && w[2] == 3);
}

static void white(uint8_t mode, uint8_t r, uint8_t g, uint8_t b, uint8_t manual,
                  uint8_t er, uint8_t eg, uint8_t eb, uint8_t ew, int line)
{
    uint8_t w = 77;
    ledtype::applyWhite(mode, r, g, b, manual, w);
    if (r != er || g != eg || b != eb || w != ew)
    {
        printf("FAIL line %d: mode %d -> %d,%d,%d,%d expected %d,%d,%d,%d\n", line, mode, r, g, b, w, er, eg, eb, ew);
        failures++;
    }
}

static void testWhite()
{
    for (int i = 0; i < 5; i++)
    {
        CHECK(ledtype::parseWhiteMode(ledtype::kWhiteModeNames[i]) == i);
        char num[2] = {(char)('0' + i), 0};
        CHECK(ledtype::parseWhiteMode(num) == i);
    }
    CHECK(ledtype::parseWhiteMode("Accurate") == ledtype::W_ACCURATE);
    CHECK(ledtype::parseWhiteMode("manual") == ledtype::W_NONE);
    CHECK(ledtype::parseWhiteMode("5") == -1);
    CHECK(ledtype::parseWhiteMode("auto") == -1);

    // none: only the manual white, colour untouched
    white(ledtype::W_NONE, 200, 100, 50, 0, 200, 100, 50, 0, __LINE__);
    white(ledtype::W_NONE, 200, 100, 50, 30, 200, 100, 50, 30, __LINE__);
    white(ledtype::W_NONE, 0, 0, 0, 255, 0, 0, 0, 255, __LINE__);
    // brighter: white = min, colour untouched, manual ignored
    white(ledtype::W_BRIGHTER, 200, 100, 50, 0, 200, 100, 50, 50, __LINE__);
    white(ledtype::W_BRIGHTER, 200, 100, 50, 255, 200, 100, 50, 50, __LINE__);
    white(ledtype::W_BRIGHTER, 255, 0, 0, 0, 255, 0, 0, 0, __LINE__);
    white(ledtype::W_BRIGHTER, 255, 255, 255, 0, 255, 255, 255, 255, __LINE__);
    // accurate: white = min, taken out of the colour
    white(ledtype::W_ACCURATE, 200, 100, 50, 0, 150, 50, 0, 50, __LINE__);
    white(ledtype::W_ACCURATE, 255, 255, 255, 0, 0, 0, 0, 255, __LINE__);
    white(ledtype::W_ACCURATE, 0, 0, 0, 0, 0, 0, 0, 0, __LINE__);
    white(ledtype::W_ACCURATE, 10, 200, 30, 99, 0, 190, 20, 10, __LINE__);
    // dual: the manual white when set, otherwise as brighter
    white(ledtype::W_DUAL, 200, 100, 50, 0, 200, 100, 50, 50, __LINE__);
    white(ledtype::W_DUAL, 200, 100, 50, 80, 200, 100, 50, 80, __LINE__);
    // max: white = brightest channel, colour untouched
    white(ledtype::W_MAX, 200, 100, 50, 0, 200, 100, 50, 200, __LINE__);
    white(ledtype::W_MAX, 10, 20, 250, 0, 10, 20, 250, 250, __LINE__);
    white(ledtype::W_MAX, 0, 0, 0, 90, 0, 0, 0, 0, __LINE__);
    // unknown mode behaves as none
    white(9, 200, 100, 50, 7, 200, 100, 50, 7, __LINE__);

    // Exhaustive: accurate never underflows and keeps r+g+b+w <= the original r+g+b.
    for (int r = 0; r < 256; r += 15)
        for (int g = 0; g < 256; g += 17)
            for (int b = 0; b < 256; b += 13)
            {
                uint8_t rr = r, gg = g, bb = b, w = 0;
                ledtype::applyWhite(ledtype::W_ACCURATE, rr, gg, bb, 0, w);
                CHECK(rr + w == r && gg + w == g && bb + w == b);
                CHECK(rr == 0 || gg == 0 || bb == 0);
            }
}

static void testOldConfigNewFields()
{
    // An old /led.json: no p2, fq or ct. One-wire type, no extra pins, default speed and
    // colour temperature.
    FakeDoc old;
    old.keys["co"] = 2;
    ledtype::Hardware h = ledtype::readHardware(old);
    CHECK(h.type == ledtype::WS2812B && h.order == ledtype::BRG);
    for (int i = 0; i < ledtype::MAX_PINS - 1; i++) CHECK(h.extra[i] == -1);
    CHECK(h.speed == -1);
    CHECK(h.cct == ledtype::kCctDefaultK);

    // A clocked strip round-trips its clock pin and speed.
    FakeDoc apa;
    apa.keys["ty"] = ledtype::APA102;
    apa.arrays["p2"] = std::vector<int>(1, 18);
    apa.keys["fq"] = 3;
    h = ledtype::readHardware(apa);
    CHECK(h.type == ledtype::APA102 && h.extra[0] == 18 && h.extra[1] == -1 && h.speed == 3);

    // A PWM RGBWW strip with its four extra channel pins and a colour temperature.
    FakeDoc pw;
    pw.keys["ty"] = ledtype::PWM_RGBWW;
    int ps[] = {26, 27, 4, 5};
    pw.arrays["p2"] = std::vector<int>(ps, ps + 4);
    pw.keys["ct"] = 3000;
    h = ledtype::readHardware(pw);
    CHECK(h.type == ledtype::PWM_RGBWW && h.extra[0] == 26 && h.extra[3] == 5 && h.cct == 3000);

    // A clocked/PWM type saved without the pins it needs drives as the old default.
    FakeDoc missing;
    missing.keys["ty"] = ledtype::PWM_RGB;
    missing.arrays["p2"] = std::vector<int>(1, 26); // needs two extra pins
    CHECK(ledtype::readHardware(missing).type == ledtype::WS2812B);
    FakeDoc noClock;
    noClock.keys["ty"] = ledtype::WS2801;
    CHECK(ledtype::readHardware(noClock).type == ledtype::WS2812B);

    // Garbage: bad pins, speed and temperature fall back or are clamped.
    FakeDoc bad;
    int bp[] = {-5, 200};
    bad.arrays["p2"] = std::vector<int>(bp, bp + 2);
    bad.keys["fq"] = 9;
    bad.keys["ct"] = 100000;
    h = ledtype::readHardware(bad);
    CHECK(h.extra[0] == -1 && h.extra[1] == -1 && h.speed == -1 && h.cct == ledtype::kCctCoolK);
}

static bool allowedPin(int p) { return p == 4 || p == 5 || p == 16 || p == 18 || (p >= 25 && p <= 27); }
static bool takenPin(int p) { return p == 5; }

static void testPins()
{
    int one[] = {16};
    CHECK(ledtype::validatePins(ledtype::WS2812B, one, 1, allowedPin, takenPin) == ledtype::PIN_OK);
    int clk[] = {16, 18};
    CHECK(ledtype::validatePins(ledtype::APA102, clk, 2, allowedPin, takenPin) == ledtype::PIN_OK);
    // The clock must differ from the data pin.
    int same[] = {16, 16};
    CHECK(ledtype::validatePins(ledtype::APA102, same, 2, allowedPin, takenPin) == ledtype::PIN_DUPLICATE);
    // The clock must be a valid output.
    int badClk[] = {16, 34};
    CHECK(ledtype::validatePins(ledtype::WS2801, badClk, 2, allowedPin, takenPin) == ledtype::PIN_INVALID);
    int noClk[] = {16, -1};
    CHECK(ledtype::validatePins(ledtype::WS2801, noClk, 2, allowedPin, takenPin) == ledtype::PIN_INVALID);
    // Wrong number of pins for the type.
    CHECK(ledtype::validatePins(ledtype::APA102, one, 1, allowedPin, takenPin) == ledtype::PIN_COUNT);
    CHECK(ledtype::validatePins(ledtype::WS2812B, clk, 2, allowedPin, takenPin) == ledtype::PIN_COUNT);
    // Held by another feature.
    int taken[] = {16, 5};
    CHECK(ledtype::validatePins(ledtype::P9813, taken, 2, allowedPin, takenPin) == ledtype::PIN_TAKEN);
    // The SP803E's PWM outputs.
    int rgb[] = {25, 26, 27};
    CHECK(ledtype::validatePins(ledtype::PWM_RGB, rgb, 3, allowedPin, takenPin) == ledtype::PIN_OK);
    int dupPwm[] = {25, 26, 25};
    CHECK(ledtype::validatePins(ledtype::PWM_RGB, dupPwm, 3, allowedPin, takenPin) == ledtype::PIN_DUPLICATE);
    int rgbww[] = {25, 26, 27, 4, 18};
    CHECK(ledtype::validatePins(ledtype::PWM_RGBWW, rgbww, 5, allowedPin, takenPin) == ledtype::PIN_OK);
    CHECK(ledtype::validatePins(ledtype::PWM_RGBWW, rgb, 3, allowedPin, takenPin) == ledtype::PIN_COUNT);
    CHECK(ledtype::validatePins(200, one, 1, allowedPin, takenPin) == ledtype::PIN_COUNT);
}

static void testSpeeds()
{
    // WLED's steps: clocked 1, 2, 5, 10, 20 MHz; PWM base/2 .. base*10/3.
    CHECK(ledtype::clockHz(0) == 1000000u && ledtype::clockHz(2) == 5000000u && ledtype::clockHz(4) == 20000000u);
    CHECK(ledtype::clockHz(-1) == 1000000u && ledtype::clockHz(7) == 1000000u);
    CHECK(ledtype::effectiveSpeed(ledtype::APA102, -1) == 0);
    CHECK(ledtype::effectiveSpeed(ledtype::PWM_RGB, -1) == 2);
    CHECK(ledtype::effectiveSpeed(ledtype::PWM_RGB, 4) == 4);
    CHECK(ledtype::pwmHz(0, 19531) == 9765 && ledtype::pwmHz(1, 19531) == 13020 && ledtype::pwmHz(2, 19531) == 19531);
    CHECK(ledtype::pwmHz(3, 19531) == 39062 && ledtype::pwmHz(4, 19531) == 65103);
    CHECK(ledtype::pwmHz(-1, 9765) == 9765);
    // 12 bits at WLED's default frequencies; fewer as it rises.
    CHECK(ledtype::pwmBits(19531, 80000000) == 12);
    CHECK(ledtype::pwmBits(9765, 40000000) == 12);
    CHECK(ledtype::pwmBits(39062, 80000000) == 11);
    CHECK(ledtype::pwmBits(65103, 80000000) == 10);
    CHECK(ledtype::pwmBits(32550, 40000000) == 10);
    for (int sp = 0; sp < ledtype::SPEED_COUNT; sp++)
    {
        const uint32_t hz = ledtype::pwmHz(sp, 19531);
        CHECK(((uint64_t)hz << ledtype::pwmBits(hz, 80000000)) <= 80000000u);
    }
}

static void testPwmMix()
{
    uint8_t o[5];
    // 1 channel: the brightest of the colour (and white).
    CHECK(ledtype::pwmMix(ledtype::PWM_1CH, 10, 200, 30, 0, 0, o) == 1 && o[0] == 200);
    CHECK(ledtype::pwmMix(ledtype::PWM_1CH, 0, 0, 0, 90, 0, o) == 1 && o[0] == 90);
    // CCT: warm then cool, split by the temperature; the sum stays the level.
    CHECK(ledtype::pwmMix(ledtype::PWM_CCT, 255, 255, 255, 0, 0, o) == 2 && o[0] == 255 && o[1] == 0);
    CHECK(ledtype::pwmMix(ledtype::PWM_CCT, 255, 255, 255, 0, 255, o) == 2 && o[0] == 0 && o[1] == 255);
    ledtype::pwmMix(ledtype::PWM_CCT, 200, 0, 0, 0, 128, o);
    CHECK(o[0] + o[1] >= 199 && o[0] + o[1] <= 201);
    // RGB / RGBW: in pin order.
    CHECK(ledtype::pwmMix(ledtype::PWM_RGB, 1, 2, 3, 99, 0, o) == 3 && o[0] == 1 && o[1] == 2 && o[2] == 3);
    CHECK(ledtype::pwmMix(ledtype::PWM_RGBW, 1, 2, 3, 4, 0, o) == 4 && o[3] == 4);
    // RGBWW: the white split into warm (4th pin) and cool (5th pin).
    CHECK(ledtype::pwmMix(ledtype::PWM_RGBWW, 1, 2, 3, 200, 0, o) == 5 && o[0] == 1 && o[3] == 200 && o[4] == 0);
    CHECK(ledtype::pwmMix(ledtype::PWM_RGBWW, 1, 2, 3, 200, 255, o) == 5 && o[3] == 0 && o[4] == 200);
    for (int pos = 0; pos < 256; pos += 5)
        for (int l = 0; l < 256; l += 7)
        {
            ledtype::pwmMix(ledtype::PWM_CCT, (uint8_t)l, 0, 0, 0, (uint8_t)pos, o);
            CHECK(o[0] + o[1] <= l + 1 && o[0] + o[1] + 1 >= l);
        }
}

static void testCct()
{
    CHECK(ledtype::cctPos(ledtype::kCctWarmK) == 0);
    CHECK(ledtype::cctPos(ledtype::kCctCoolK) == 255);
    CHECK(ledtype::cctPos(1000) == 0 && ledtype::cctPos(20000) == 255);
    CHECK(ledtype::kelvinFromPos(0) == ledtype::kCctWarmK && ledtype::kelvinFromPos(255) == ledtype::kCctCoolK);
    for (int p = 0; p < 256; p++) CHECK(ledtype::cctPos(ledtype::kelvinFromPos(p)) == p);
    // WLED's "cct": 0-255 relative or Kelvin.
    CHECK(ledtype::cctFromWled(0) == ledtype::kCctWarmK);
    CHECK(ledtype::cctFromWled(255) == ledtype::kCctCoolK);
    CHECK(ledtype::cctFromWled(4000) == 4000);
    CHECK(ledtype::cctFromWled(1900) == ledtype::kCctWarmK);
    CHECK(ledtype::cctFromWled(500) == -1 && ledtype::cctFromWled(-3) == -1);
    // Home Assistant's color_temp: Kelvin, or mireds.
    CHECK(ledtype::cctFromHa(4000) == 4000);
    CHECK(ledtype::cctFromHa(250) == 4000);
    CHECK(ledtype::cctFromHa(370) == 2703);
    CHECK(ledtype::cctFromHa(153) == ledtype::kCctCoolK);
    CHECK(ledtype::cctFromHa(10) == -1);
    // Home Assistant's rgbww colour: c and w.
    uint8_t level = 0;
    CHECK(ledtype::cctFromColdWarm(0, 200, level) == ledtype::kCctWarmK && level == 200);
    CHECK(ledtype::cctFromColdWarm(150, 0, level) == ledtype::kCctCoolK && level == 150);
    const int mid = ledtype::cctFromColdWarm(100, 100, level);
    CHECK(level == 100 && mid > 4550 && mid < 4650);
    CHECK(ledtype::cctFromColdWarm(0, 0, level) == -1 && level == 0);
}

int main()
{
    testOldConfigDefaults();
    testOldConfigNewFields();
    testTypes();
    testOrders();
    testWhite();
    testPins();
    testSpeeds();
    testPwmMix();
    testCct();
    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("led types: ok\n");
    return 0;
}
