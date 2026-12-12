#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>

/**
 * What the Unit C6L's own display shows, and the pixels for it.
 *
 * The panel is a 0.66" SSD1306 of 64x48 (M5GFX: Panel_SSD1306, 64x48, column
 * offset 32, SPI on SCK 20 / MOSI 21, CS 6, DC 18, RST 15). Three lines:
 *
 *   [signal bars] -67 dBm      or  sem Wi-Fi
 *   438940 L                   (double height; a dash with no sensor reading)
 *   12.5 L/min                 (only while water runs)
 *
 * Pure: no Arduino, so it runs on the host (tools/test_unit_c6l_screen.cpp).
 * src/UnitC6LDisplay.cpp owns the panel and feeds it.
 */
namespace unitc6l
{
namespace screen
{
constexpr uint8_t WIDTH = 64;
constexpr uint8_t HEIGHT = 48;
constexpr uint16_t BUFFER_BYTES = WIDTH * HEIGHT / 8; // SSD1306 pages: 6 x 64
constexpr uint8_t LINE_CHARS = 10;                    // 6 px a character
// The em dash, in UTF-8: the one non-ASCII text the screen draws.
constexpr const char *NO_READING = "\xE2\x80\x94";

struct Input
{
  bool wifiConnected = false;
  int rssi = 0;           // dBm, only read when connected
  bool hasReading = false; // a fresh LDC1612 sample
  double liters = 0.0;
  double flow = 0.0;      // L/min
};

struct Text
{
  uint8_t bars = 0;        // 0-4, drawn only when connected
  bool wifiConnected = false;
  char wifi[LINE_CHARS + 1] = {};
  char liters[LINE_CHARS + 1] = {};
  char flow[LINE_CHARS + 1] = {};
};

inline uint8_t rssiBars(int rssi)
{
  if (rssi >= -55)
    return 4;
  if (rssi >= -65)
    return 3;
  if (rssi >= -75)
    return 2;
  if (rssi >= -85)
    return 1;
  return 0;
}

inline Text compose(const Input &in)
{
  Text out;
  out.wifiConnected = in.wifiConnected;
  if (in.wifiConnected)
  {
    out.bars = rssiBars(in.rssi);
    int rssi = in.rssi < -199 ? -199 : (in.rssi > 0 ? 0 : in.rssi);
    snprintf(out.wifi, sizeof(out.wifi), "%d dBm", rssi);
  }
  else
  {
    snprintf(out.wifi, sizeof(out.wifi), "sem Wi-Fi");
  }

  if (!in.hasReading)
  {
    snprintf(out.liters, sizeof(out.liters), "%s", NO_READING);
    return out;
  }
  // Whole litres: the dial counts them, and eight digits plus " L" still fit.
  double liters = in.liters < 0.0 ? 0.0 : in.liters;
  if (liters > 99999999.0)
    liters = 99999999.0;
  snprintf(out.liters, sizeof(out.liters), "%lu L", static_cast<unsigned long>(liters));
  if (in.flow > 0.0)
  {
    if (in.flow < 99.95)
      snprintf(out.flow, sizeof(out.flow), "%.1f L/min", in.flow);
    else
      snprintf(out.flow, sizeof(out.flow), "%lu L/min",
               static_cast<unsigned long>(in.flow > 9999.0 ? 9999.0 : in.flow + 0.5));
  }
  return out;
}

/** 5x7 glyphs, one byte a column, bit 0 at the top (the classic glcd layout).
 *  Only the characters compose() can produce. */
inline const uint8_t *glyph(char c)
{
  static const uint8_t blank[5] = {0, 0, 0, 0, 0};
  static const struct
  {
    char c;
    uint8_t cols[5];
  } table[] = {
      {'-', {0x08, 0x08, 0x08, 0x08, 0x08}}, {'.', {0x00, 0x60, 0x60, 0x00, 0x00}},
      {'/', {0x20, 0x10, 0x08, 0x04, 0x02}}, {'0', {0x3E, 0x51, 0x49, 0x45, 0x3E}},
      {'1', {0x00, 0x42, 0x7F, 0x40, 0x00}}, {'2', {0x42, 0x61, 0x51, 0x49, 0x46}},
      {'3', {0x21, 0x41, 0x45, 0x4B, 0x31}}, {'4', {0x18, 0x14, 0x12, 0x7F, 0x10}},
      {'5', {0x27, 0x45, 0x45, 0x45, 0x39}}, {'6', {0x3C, 0x4A, 0x49, 0x49, 0x30}},
      {'7', {0x01, 0x71, 0x09, 0x05, 0x03}}, {'8', {0x36, 0x49, 0x49, 0x49, 0x36}},
      {'9', {0x06, 0x49, 0x49, 0x29, 0x1E}}, {'B', {0x7F, 0x49, 0x49, 0x49, 0x36}},
      {'F', {0x7F, 0x09, 0x09, 0x09, 0x01}}, {'L', {0x7F, 0x40, 0x40, 0x40, 0x40}},
      {'W', {0x3F, 0x40, 0x38, 0x40, 0x3F}}, {'d', {0x38, 0x44, 0x44, 0x48, 0x7F}},
      {'e', {0x38, 0x54, 0x54, 0x54, 0x18}}, {'i', {0x00, 0x44, 0x7D, 0x40, 0x00}},
      {'m', {0x7C, 0x04, 0x18, 0x04, 0x78}}, {'n', {0x7C, 0x08, 0x04, 0x04, 0x78}},
      {'s', {0x48, 0x54, 0x54, 0x54, 0x20}},
  };
  for (const auto &entry : table)
    if (entry.c == c)
      return entry.cols;
  return blank;
}

class Frame
{
public:
  uint8_t buffer[BUFFER_BYTES] = {};

  void clear() { memset(buffer, 0, sizeof(buffer)); }

  void set(int x, int y)
  {
    if (x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT)
      return;
    buffer[(y / 8) * WIDTH + x] |= static_cast<uint8_t>(1u << (y % 8));
  }

  bool get(int x, int y) const
  {
    if (x < 0 || y < 0 || x >= WIDTH || y >= HEIGHT)
      return false;
    return (buffer[(y / 8) * WIDTH + x] >> (y % 8)) & 1u;
  }

  /** Text at (x, y), 6 px a character; `tall` doubles the height. Returns the
   *  x after the last character. The UTF-8 em dash is drawn as a long bar. */
  int text(int x, int y, const char *s, bool tall = false)
  {
    const int scale = tall ? 2 : 1;
    while (*s)
    {
      if (static_cast<uint8_t>(s[0]) == 0xE2 && static_cast<uint8_t>(s[1]) == 0x80 &&
          static_cast<uint8_t>(s[2]) == 0x94)
      {
        for (int dx = 0; dx < 11; dx++)
          for (int dy = 3 * scale; dy < 4 * scale; dy++)
            set(x + dx, y + dy);
        x += 12;
        s += 3;
        continue;
      }
      const uint8_t *cols = glyph(*s);
      for (int col = 0; col < 5; col++)
        for (int row = 0; row < 7; row++)
          if ((cols[col] >> row) & 1u)
            for (int dy = 0; dy < scale; dy++)
              set(x + col, y + row * scale + dy);
      x += 6;
      s++;
    }
    return x;
  }

  /** Four bars, 2 px wide with 1 px between, rising from 2 to 8 px, bottom at
   *  y + 7. Unlit bars are drawn as a dot on the baseline. */
  void bars(int x, int y, uint8_t lit)
  {
    for (int i = 0; i < 4; i++)
    {
      const int height = 2 * (i + 1);
      const int top = i < lit ? y + 8 - height : y + 7;
      for (int dx = 0; dx < 2; dx++)
        for (int yy = top; yy <= y + 7; yy++)
          set(x + i * 3 + dx, yy);
    }
  }
};

/** The whole screen for one Text. */
inline void render(const Text &t, Frame &frame)
{
  frame.clear();
  if (t.wifiConnected)
  {
    frame.bars(0, 0, t.bars);
    frame.text(14, 0, t.wifi);
  }
  else
  {
    frame.text(0, 0, t.wifi);
  }
  frame.text(0, 14, t.liters, true);
  frame.text(0, 36, t.flow);
}

/** Bright while anything changes or water runs; dim after a quiet minute. */
class Dimmer
{
public:
  static constexpr uint32_t QUIET_MS = 60000;

  /** Returns true when the panel should be bright. */
  bool update(const Text &t, uint32_t nowMs)
  {
    const bool changed = !seen || strcmp(t.liters, lastLiters) != 0 || t.wifiConnected != lastWifi;
    if (changed || t.flow[0] != '\0')
      lastChangeMs = nowMs;
    seen = true;
    lastWifi = t.wifiConnected;
    memcpy(lastLiters, t.liters, sizeof(lastLiters));
    return nowMs - lastChangeMs < QUIET_MS;
  }

private:
  bool seen = false;
  bool lastWifi = false;
  char lastLiters[LINE_CHARS + 1] = {};
  uint32_t lastChangeMs = 0;
};
} // namespace screen
} // namespace unitc6l
