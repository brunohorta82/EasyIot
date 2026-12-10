#pragma once

// Strip chip types, colour orders and the white channel of the addressable LED
// strip, in the WLED spirit. Plain C++11: no Arduino, no libraries, PC-testable
// (tools/test_led_types.cpp).
//
// Every index below is stored in /led.json and travels over MQTT and the local
// API, so the lists are append-only: never reorder, never remove, never reuse.
// A strip saved before these fields existed has none of them and loads as
// type 0 (WS2812B), order 0 (GRB) and white mode 0, exactly what it drove before.
#include <stdint.h>
#include <string.h>
#include <strings.h>

namespace ledtype
{
    /** How the bits are clocked out on the single data wire. */
    enum Timing : uint8_t
    {
        T_800K = 0, // WS2812x family
        T_400K,     // WS2811 in its slow mode
        T_SK6812,   // SK6812 / LC8812
        T_WS2805,   // WS2814 / WS2805
        T_TM1814,   // inverted signal, current settings in front of the data
        T_TM1914,   // inverted signal, mode settings in front of the data
    };

    enum StripType : uint8_t
    {
        WS2812B = 0, // WS2812B / WS2813 / WS2815 / WS2811 at 800 kHz
        WS2811_400K,
        SK6812_RGB,
        GS8208,
        TM1914,
        SK6812_RGBW,
        WS2814_RGBW,
        TM1814_RGBW,
        UCS8904_RGBW,
        TYPE_COUNT
    };

    struct TypeInfo
    {
        const char *key;   // stable name accepted over MQTT and the API
        const char *label; // what the panel shows
        uint8_t channels;  // 3 = RGB, 4 = RGBW
        uint8_t timing;    // Timing
        uint8_t bits;      // bits per channel on the wire (8, or 16 for UCS8904)
    };

    static const TypeInfo kTypes[TYPE_COUNT] = {
        {"WS2812B", "WS2812B / WS2813 / WS2815 (800 kHz)", 3, T_800K, 8},
        {"WS2811_400K", "WS2811 (400 kHz)", 3, T_400K, 8},
        {"SK6812_RGB", "SK6812 RGB", 3, T_SK6812, 8},
        {"GS8208", "GS8208", 3, T_800K, 8},
        {"TM1914", "TM1914", 3, T_TM1914, 8},
        {"SK6812_RGBW", "SK6812 RGBW", 4, T_SK6812, 8},
        {"WS2814", "WS2814 RGBW / RGBWW", 4, T_WS2805, 8},
        {"TM1814", "TM1814 RGBW", 4, T_TM1814, 8},
        {"UCS8904", "UCS8904 RGBW (16 bits)", 4, T_800K, 16},
    };

    /** Colour orders: the order the three colour bytes go out on the wire. Indices
     *  are the ones the firmware has stored as "co" since 9.225. */
    enum ColorOrder : uint8_t
    {
        GRB = 0, RGB, BRG, RBG, GBR, BGR, ORDER_COUNT
    };
    static const char *const kOrderNames[ORDER_COUNT] = {"GRB", "RGB", "BRG", "RBG", "GBR", "BGR"};

    /** White channel derived from the colour, as WLED's "auto white" modes. */
    enum WhiteMode : uint8_t
    {
        W_NONE = 0, // only the manual white value
        W_BRIGHTER, // white = min(r,g,b), colour unchanged
        W_ACCURATE, // white = min(r,g,b), taken out of the colour
        W_DUAL,     // the manual white when set, otherwise as BRIGHTER
        W_MAX,      // white = max(r,g,b), colour unchanged
        WHITE_MODE_COUNT
    };
    static const char *const kWhiteModeNames[WHITE_MODE_COUNT] = {"none", "brighter", "accurate", "dual", "max"};

    inline bool validType(int t) { return t >= 0 && t < TYPE_COUNT; }
    inline bool isRgbw(uint8_t t) { return validType(t) && kTypes[t].channels == 4; }

    /** Stored or received index; anything unknown (a newer firmware's type, garbage) is
     *  the old default, so the strip keeps driving as WS2812B. */
    inline uint8_t typeOrDefault(int t) { return validType(t) ? (uint8_t)t : (uint8_t)WS2812B; }
    inline uint8_t orderOrDefault(int o) { return (o >= 0 && o < ORDER_COUNT) ? (uint8_t)o : (uint8_t)GRB; }
    inline uint8_t whiteModeOrDefault(int m) { return (m >= 0 && m < WHITE_MODE_COUNT) ? (uint8_t)m : (uint8_t)W_NONE; }

    /** Type by key ("SK6812_RGBW"), by label, or by index written as text. -1 when unknown. */
    inline int parseType(const char *s)
    {
        if (!s || !*s) return -1;
        while (*s == ' ') s++;
        if (*s >= '0' && *s <= '9')
        {
            int v = 0;
            for (const char *p = s; *p; p++)
            {
                if (*p < '0' || *p > '9') return -1;
                v = v * 10 + (*p - '0');
                if (v > 255) return -1;
            }
            return validType(v) ? v : -1;
        }
        for (int i = 0; i < TYPE_COUNT; i++)
            if (strcasecmp(s, kTypes[i].key) == 0 || strcasecmp(s, kTypes[i].label) == 0) return i;
        // Common spellings people type.
        if (strcasecmp(s, "WS2813") == 0 || strcasecmp(s, "WS2815") == 0 || strcasecmp(s, "WS2812") == 0 ||
            strcasecmp(s, "WS281X") == 0 || strcasecmp(s, "WS2811") == 0)
            return WS2812B;
        if (strcasecmp(s, "SK6812") == 0) return SK6812_RGB;
        if (strcasecmp(s, "WS2814_RGBW") == 0 || strcasecmp(s, "WS2814_RGBWW") == 0) return WS2814_RGBW;
        if (strcasecmp(s, "TM1814_RGBW") == 0) return TM1814_RGBW;
        if (strcasecmp(s, "UCS8904_RGBW") == 0) return UCS8904_RGBW;
        return -1;
    }

    /** Order by name ("BRG"), or by index written as text. -1 when unknown. */
    inline int parseOrder(const char *s)
    {
        if (!s || !*s) return -1;
        while (*s == ' ') s++;
        if (s[0] >= '0' && s[0] <= '9' && s[1] == '\0') return (s[0] - '0') < ORDER_COUNT ? s[0] - '0' : -1;
        for (int i = 0; i < ORDER_COUNT; i++)
            if (strcasecmp(s, kOrderNames[i]) == 0) return i;
        return -1;
    }

    /** White mode by name ("accurate"), or by index written as text. -1 when unknown. */
    inline int parseWhiteMode(const char *s)
    {
        if (!s || !*s) return -1;
        while (*s == ' ') s++;
        if (s[0] >= '0' && s[0] <= '9' && s[1] == '\0') return (s[0] - '0') < WHITE_MODE_COUNT ? s[0] - '0' : -1;
        for (int i = 0; i < WHITE_MODE_COUNT; i++)
            if (strcasecmp(s, kWhiteModeNames[i]) == 0) return i;
        if (strcasecmp(s, "manual") == 0) return W_NONE;
        return -1;
    }

    /** The three colour bytes in wire order. */
    inline void toWire(uint8_t order, uint8_t r, uint8_t g, uint8_t b, uint8_t out[3])
    {
        switch (order)
        {
        case RGB: out[0] = r; out[1] = g; out[2] = b; break;
        case BRG: out[0] = b; out[1] = r; out[2] = g; break;
        case RBG: out[0] = r; out[1] = b; out[2] = g; break;
        case GBR: out[0] = g; out[1] = b; out[2] = r; break;
        case BGR: out[0] = b; out[1] = g; out[2] = r; break;
        case GRB:
        default: out[0] = g; out[1] = r; out[2] = b; break;
        }
    }

    /** WLED's auto-white: derive the white channel from the colour. manualW is the
     *  strip's white value; only NONE and DUAL use it, as in WLED. */
    inline void applyWhite(uint8_t mode, uint8_t &r, uint8_t &g, uint8_t &b, uint8_t manualW, uint8_t &w)
    {
        if (mode == W_NONE || mode >= WHITE_MODE_COUNT) { w = manualW; return; }
        if (mode == W_DUAL && manualW > 0) { w = manualW; return; }
        if (mode == W_MAX)
        {
            w = r > g ? (r > b ? r : b) : (g > b ? g : b);
            return;
        }
        w = r < g ? (r < b ? r : b) : (g < b ? g : b);
        if (mode == W_ACCURATE)
        {
            r -= w;
            g -= w;
            b -= w;
        }
    }

    /** The strip's hardware settings as saved in /led.json. */
    struct Hardware
    {
        uint8_t type = WS2812B;
        uint8_t order = GRB;
        uint8_t whiteMode = W_NONE;
        uint8_t white = 0;
    };

    /** Read the saved hardware settings. J is ArduinoJson's document on the device and
     *  a stand-in in the host test: each key reads as `doc[key] | default`, so a file
     *  written before a key existed gets the old behaviour. */
    template <typename J>
    Hardware readHardware(const J &doc)
    {
        Hardware h;
        h.type = typeOrDefault(doc["ty"] | 0);
        h.order = orderOrDefault(doc["co"] | 0);
        h.whiteMode = whiteModeOrDefault(doc["wm"] | 0);
        const int w = doc["wh"] | 0;
        h.white = (uint8_t)(w < 0 ? 0 : (w > 255 ? 255 : w));
        return h;
    }
} // namespace ledtype
