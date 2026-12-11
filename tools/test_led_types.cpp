// Host test for the strip types, colour orders and white channel (include/LedStripTypes.h):
//   g++ -std=c++11 -Wall -Wextra -O1 -fsanitize=address,undefined -I include tools/test_led_types.cpp -o t && ./t
#include "LedStripTypes.h"
#include <map>
#include <stdio.h>
#include <string>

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
struct FakeValue
{
    bool present;
    int value;
    int operator|(int fallback) const { return present ? value : fallback; }
};
struct FakeDoc
{
    std::map<std::string, int> keys;
    FakeValue operator[](const char *k) const
    {
        std::map<std::string, int>::const_iterator it = keys.find(k);
        return it == keys.end() ? FakeValue{false, 0} : FakeValue{true, it->second};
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
    CHECK(ledtype::TYPE_COUNT == 9);

    for (int i = 0; i < ledtype::TYPE_COUNT; i++)
    {
        CHECK(ledtype::parseType(ledtype::kTypes[i].key) == i);
        CHECK(ledtype::parseType(ledtype::kTypes[i].label) == i);
        char num[4];
        snprintf(num, sizeof(num), "%d", i);
        CHECK(ledtype::parseType(num) == i);
        CHECK(ledtype::isRgbw((uint8_t)i) == (i >= ledtype::SK6812_RGBW));
        CHECK(ledtype::kTypes[i].bits == (i == ledtype::UCS8904_RGBW ? 16 : 8));
    }
    CHECK(ledtype::parseType("sk6812_rgbw") == ledtype::SK6812_RGBW);
    CHECK(ledtype::parseType("WS2813") == ledtype::WS2812B);
    CHECK(ledtype::parseType("WS2815") == ledtype::WS2812B);
    CHECK(ledtype::parseType("WS2814_RGBWW") == ledtype::WS2814_RGBW);
    CHECK(ledtype::parseType("SK6812") == ledtype::SK6812_RGB);
    CHECK(ledtype::parseType("APA102") == -1); // clocked strips are not in yet
    CHECK(ledtype::parseType("9") == -1);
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

int main()
{
    testOldConfigDefaults();
    testTypes();
    testOrders();
    testWhite();
    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("led types: ok\n");
    return 0;
}
