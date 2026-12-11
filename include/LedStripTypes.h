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
        T_CLOCKED,  // data + clock wires (SPI peripheral, any pins)
        T_PWM,      // analog strip: one LEDC PWM output per channel
    };

    /** The kind of output a type needs, and so how many pins. */
    enum Kind : uint8_t
    {
        K_ONEWIRE = 0, // one data pin
        K_CLOCKED,     // data pin + clock pin
        K_PWM,         // one pin per channel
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
        // Part 3: clocked (two-wire) strips. Data + clock pin, speed selectable.
        APA102,  // APA102 / SK9822
        WS2801,
        LPD8806,
        LPD6803,
        P9813,
        // Part 4: analog strips on PWM (LEDC), one pin per channel. The whole strip is one
        // pixel, as WLED's analog busses are.
        PWM_1CH,   // single colour (white)
        PWM_CCT,   // warm white + cool white
        PWM_RGB,
        PWM_RGBW,
        PWM_RGBWW, // R, G, B, warm white, cool white
        TYPE_COUNT
    };

    struct TypeInfo
    {
        const char *key;   // stable name accepted over MQTT and the API
        const char *label; // what the panel shows
        uint8_t channels;  // 3 = RGB, 4 = RGBW; PWM: outputs (1 to 5)
        uint8_t timing;    // Timing
        uint8_t bits;      // bits per channel on the wire (8, or 16 for UCS8904)
        uint8_t orderHint; // the colour order the chip usually wants (a ColorOrder index)
    };

    static const TypeInfo kTypes[TYPE_COUNT] = {
        {"WS2812B", "WS2812B / WS2813 / WS2815 (800 kHz)", 3, T_800K, 8, 0},
        {"WS2811_400K", "WS2811 (400 kHz)", 3, T_400K, 8, 0},
        {"SK6812_RGB", "SK6812 RGB", 3, T_SK6812, 8, 0},
        {"GS8208", "GS8208", 3, T_800K, 8, 0},
        {"TM1914", "TM1914", 3, T_TM1914, 8, 0},
        {"SK6812_RGBW", "SK6812 RGBW", 4, T_SK6812, 8, 0},
        {"WS2814", "WS2814 RGBW / RGBWW", 4, T_WS2805, 8, 0},
        {"TM1814", "TM1814 RGBW", 4, T_TM1814, 8, 0},
        {"UCS8904", "UCS8904 RGBW (16 bits)", 4, T_800K, 16, 0},
        // Order hints are each chip's own wire order (ColorOrder: 0 GRB, 1 RGB, 5 BGR).
        {"APA102", "APA102 / SK9822 (dados + relógio)", 3, T_CLOCKED, 8, 5},
        {"WS2801", "WS2801 (dados + relógio)", 3, T_CLOCKED, 8, 1},
        {"LPD8806", "LPD8806 (dados + relógio)", 3, T_CLOCKED, 7, 0},
        {"LPD6803", "LPD6803 (dados + relógio)", 3, T_CLOCKED, 5, 1},
        {"P9813", "P9813 (dados + relógio)", 3, T_CLOCKED, 8, 5},
        {"PWM_1CH", "PWM 1 canal (uma cor)", 1, T_PWM, 8, 1},
        {"PWM_CCT", "PWM 2 canais (branco quente + frio)", 2, T_PWM, 8, 1},
        {"PWM_RGB", "PWM 3 canais (RGB)", 3, T_PWM, 8, 1},
        {"PWM_RGBW", "PWM 4 canais (RGBW)", 4, T_PWM, 8, 1},
        {"PWM_RGBWW", "PWM 5 canais (RGB + quente + frio)", 5, T_PWM, 8, 1},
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
    inline uint8_t kindOf(uint8_t t)
    {
        if (!validType(t)) return K_ONEWIRE;
        return kTypes[t].timing == T_CLOCKED ? K_CLOCKED : (kTypes[t].timing == T_PWM ? K_PWM : K_ONEWIRE);
    }
    inline bool isClocked(uint8_t t) { return kindOf(t) == K_CLOCKED; }
    inline bool isPwm(uint8_t t) { return kindOf(t) == K_PWM; }
    /** Does the type have a white output fed from the white mode (RGBW, and RGBWW on PWM)? */
    inline bool hasWhite(uint8_t t) { return validType(t) && kTypes[t].channels >= 4; }
    /** Does the type have a warm/cool pair, and so a colour temperature? */
    inline bool hasCct(uint8_t t) { return t == PWM_CCT || t == PWM_RGBWW; }
    /** Pins the type needs: data; data + clock; or one per PWM channel. */
    inline uint8_t pinCount(uint8_t t)
    {
        const uint8_t k = kindOf(t);
        return k == K_CLOCKED ? 2 : (k == K_PWM ? kTypes[t].channels : 1);
    }
    /** Home Assistant colour mode (also "color_mode" in led/state). */
    inline const char *colorMode(uint8_t t)
    {
        switch (t)
        {
        case PWM_1CH: return "brightness";
        case PWM_CCT: return "color_temp";
        case PWM_RGBWW: return "rgbww";
        default: return isRgbw(t) ? "rgbw" : "rgb";
        }
    }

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
        if (strcasecmp(s, "SK9822") == 0 || strcasecmp(s, "DOTSTAR") == 0) return APA102;
        if (strcasecmp(s, "PWM") == 0 || strcasecmp(s, "PWM_WHITE") == 0) return PWM_1CH;
        if (strcasecmp(s, "PWM_WW_CW") == 0 || strcasecmp(s, "CCT") == 0) return PWM_CCT;
        if (strcasecmp(s, "PWM_RGBCCT") == 0) return PWM_RGBWW;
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

    // ---- Speed: clock of the clocked strips, frequency of the PWM ones ----------------
    // WLED's five steps (Slowest .. Fastest), stored as an index. -1 = the type's default:
    // the first step for clocked strips (1 MHz, WLED's default), the middle one for PWM.
    constexpr int SPEED_COUNT = 5;
    static const uint16_t kClockKHz[SPEED_COUNT] = {1000, 2000, 5000, 10000, 20000};
    inline int speedOrDefault(int s) { return (s >= 0 && s < SPEED_COUNT) ? s : -1; }
    inline int effectiveSpeed(uint8_t type, int s)
    {
        if (s >= 0 && s < SPEED_COUNT) return s;
        return isPwm(type) ? 2 : 0;
    }
    inline uint32_t clockHz(int s) { return (uint32_t)kClockKHz[(s >= 0 && s < SPEED_COUNT) ? s : 0] * 1000u; }
    /** PWM frequency as WLED picks it: base/2, base*2/3, base, base*2, base*10/3. The base is
     *  WLED_PWM_FREQ: 19531 Hz on the ESP32 (80 MHz APB), 9765 Hz with the 40 MHz XTAL clock
     *  (C3, C6). */
    inline uint32_t pwmHz(int s, uint32_t base)
    {
        switch (s)
        {
        case 0: return base / 2;
        case 1: return base * 2 / 3;
        case 3: return base * 2;
        case 4: return base * 10 / 3;
        default: return base;
        }
    }
    /** LEDC resolution for a frequency: up to 12 bits, as many as the clock allows. */
    inline uint8_t pwmBits(uint32_t hz, uint32_t clockHz)
    {
        uint8_t bits = 12;
        while (bits > 4 && (uint64_t)hz << bits > clockHz) bits--;
        return bits;
    }

    // ---- Colour temperature (CCT and RGBWW on PWM) ---------------------------------------
    // Kept and published in Kelvin, between the warm and cool whites below; Home Assistant
    // gets color_temp in Kelvin (color_temp_kelvin). Commands take Kelvin, mireds (< 1000,
    // Home Assistant without the Kelvin flag) or WLED's relative 0-255 ("cct" only).
    constexpr uint16_t kCctWarmK = 2700;
    constexpr uint16_t kCctCoolK = 6500;
    constexpr uint16_t kCctDefaultK = 4000;
    inline uint16_t clampKelvin(long k) { return (uint16_t)(k < kCctWarmK ? kCctWarmK : (k > kCctCoolK ? kCctCoolK : k)); }
    /** Kelvin to 0 (all warm) .. 255 (all cool). */
    inline uint8_t cctPos(uint16_t k)
    {
        const long c = clampKelvin(k);
        return (uint8_t)(((c - kCctWarmK) * 255 + (kCctCoolK - kCctWarmK) / 2) / (kCctCoolK - kCctWarmK));
    }
    inline uint16_t kelvinFromPos(int pos)
    {
        pos = pos < 0 ? 0 : (pos > 255 ? 255 : pos);
        return (uint16_t)(kCctWarmK + ((long)pos * (kCctCoolK - kCctWarmK) + 127) / 255);
    }
    /** "cct" as WLED takes it: 0-255 relative, 1000 and up Kelvin. -1 when out of range. */
    inline int cctFromWled(long v)
    {
        if (v >= 0 && v <= 255) return kelvinFromPos((int)v);
        if (v >= 1000 && v <= 20000) return clampKelvin(v);
        return -1;
    }
    /** Home Assistant's color_temp: Kelvin, or mireds when below 1000. -1 when invalid. */
    inline int cctFromHa(long v)
    {
        if (v >= 1000 && v <= 20000) return clampKelvin(v);
        if (v >= 50 && v < 1000) return clampKelvin((1000000L + v / 2) / v);
        return -1;
    }
    /** Home Assistant's rgbww colour: cold (c) and warm (w) whites. Gives the white level and
     *  the temperature; with both at 0 the temperature is left as it was (returns -1). */
    inline int cctFromColdWarm(uint8_t c, uint8_t w, uint8_t &level)
    {
        level = c > w ? c : w;
        if (c == 0 && w == 0) return -1;
        return kelvinFromPos((int)(((long)c * 255 + (c + w) / 2) / (c + w)));
    }

    /** The PWM channel values of one pixel, before brightness and gamma.
     *  r, g, b: the colour; w: the white from applyWhite (RGBW, RGBWW). out[] follows the
     *  pin order: 1CH [level], CCT [warm, cool], RGB [r, g, b], RGBW [r, g, b, w],
     *  RGBWW [r, g, b, warm, cool]. Single-colour and CCT strips take their level from the
     *  brightest channel, so effects still breathe, blink and fade on them. Returns the count. */
    inline uint8_t pwmMix(uint8_t type, uint8_t r, uint8_t g, uint8_t b, uint8_t w, uint8_t pos, uint8_t out[5])
    {
        uint8_t level = r > g ? r : g;
        if (b > level) level = b;
        if (w > level) level = w;
        switch (type)
        {
        case PWM_1CH:
            out[0] = level;
            return 1;
        case PWM_CCT:
            out[0] = (uint8_t)((level * (255 - pos) + 127) / 255);
            out[1] = (uint8_t)((level * pos + 127) / 255);
            return 2;
        case PWM_RGBW:
            out[0] = r; out[1] = g; out[2] = b; out[3] = w;
            return 4;
        case PWM_RGBWW:
            out[0] = r; out[1] = g; out[2] = b;
            out[3] = (uint8_t)((w * (255 - pos) + 127) / 255);
            out[4] = (uint8_t)((w * pos + 127) / 255);
            return 5;
        case PWM_RGB:
        default:
            out[0] = r; out[1] = g; out[2] = b;
            return 3;
        }
    }

    // ---- Pins -------------------------------------------------------------------------
    constexpr int MAX_PINS = 5;
    enum PinError : uint8_t
    {
        PIN_OK = 0,
        PIN_INVALID = 2,   // not an output this board allows (same code as ledStripCreate)
        PIN_TAKEN = 5,     // another feature has it
        PIN_COUNT = 8,     // not as many pins as the type needs
        PIN_DUPLICATE = 9, // the same pin twice (for example clock = data)
    };
    /** Check the pins a type would drive. allowed(pin): may the strip drive it; taken(pin):
     *  does another feature hold it. */
    template <typename Allowed, typename Taken>
    uint8_t validatePins(uint8_t type, const int *pins, int n, Allowed allowed, Taken taken)
    {
        if (!validType(type) || n != pinCount(type)) return PIN_COUNT;
        for (int i = 0; i < n; i++)
        {
            if (pins[i] < 0 || !allowed(pins[i])) return PIN_INVALID;
            for (int j = 0; j < i; j++)
                if (pins[j] == pins[i]) return PIN_DUPLICATE;
        }
        for (int i = 0; i < n; i++)
            if (taken(pins[i])) return PIN_TAKEN;
        return PIN_OK;
    }

    /** The strip's hardware settings as saved in /led.json. */
    struct Hardware
    {
        uint8_t type = WS2812B;
        uint8_t order = GRB;
        uint8_t whiteMode = W_NONE;
        uint8_t white = 0;
        // The pins after the data pin ("pin"): the clock, or PWM channels 2 to 5. -1 = none.
        int8_t extra[MAX_PINS - 1] = {-1, -1, -1, -1};
        int8_t speed = -1;            // index into the speed steps; -1 = the type's default
        uint16_t cct = kCctDefaultK;  // Kelvin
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
        for (int i = 0; i < MAX_PINS - 1; i++)
        {
            const int p = doc["p2"][i] | -1;
            h.extra[i] = (int8_t)((p >= 0 && p < 64) ? p : -1);
        }
        h.speed = (int8_t)speedOrDefault(doc["fq"] | -1);
        h.cct = clampKelvin(doc["ct"] | (int)kCctDefaultK);
        // A clocked or PWM type saved without the pins it needs (a newer firmware's file,
        // a hand edit) is driven as the old default rather than not at all.
        for (int i = 0; i + 1 < pinCount(h.type); i++)
            if (h.extra[i] < 0) h.type = WS2812B;
        return h;
    }
} // namespace ledtype
