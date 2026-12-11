#pragma once
// The LED strip's output, on NeoPixelBus (the library WLED uses). Only built with
// -D LED_STRIP. One small interface over the handful of NeoPixelBus types the strip
// types need, so the strip code never deals with templates.
//
// Colour order is done here in software, as WLED does: every 3-channel bus uses the
// RGB feature (bytes go out in the order they are given) and the order is applied
// before the pixel is stored. Changing the order therefore never rebuilds the bus.
//
// Output method per core:
//   Arduino 2.x (IDF 4.4: ESP32, ESP32-C3): RMT channel 0, NeoEsp32RmtN* (legacy RMT
//     driver, the one this core's own HAL uses as well).
//   Arduino 3.x (IDF 5.x: ESP32-C6): RMT through the new driver (rmt_tx.h), NeoEsp32RmtX*,
//     from the library's CORE3 branch. The legacy driver would abort at boot next to
//     the core's own RMT use, and the 2.8.x release has no RMT method on the C6 at all.
//     No C6 env carries the strip today (the Rega dropped it); a C6 env that adds
//     -D LED_STRIP needs NeoPixelBus=https://github.com/Makuna/NeoPixelBus.git#76afe83
//     (CORE3 branch, builds on Arduino 3.3 / IDF 5.5).
//
// Clocked strips (APA102/SK9822, WS2801, LPD8806, LPD6803, P9813) go out on the SPI
// peripheral, routed to any two pins through the GPIO matrix, at the selected clock
// (NeoPixelBus's *SpiHzMethod). Analog strips drive one LEDC PWM output per channel.
#ifdef LED_STRIP

#include <Arduino.h>
#include <new>
#include <NeoPixelBus.h>
#include <soc/soc_caps.h>
#include "LedStripTypes.h"

class LedBus
{
public:
    virtual ~LedBus() {}
    virtual void begin() = 0;
    /** r, g, b in wire order (see ledtype::toWire); w ignored on 3-channel strips. */
    virtual void set(uint16_t i, const uint8_t c[3], uint8_t w) = 0;
    virtual void show() = 0;
    virtual void clear() = 0;
    virtual uint16_t count() const = 0;
    /** PWM strips only: one duty per channel, 0..65535, already gamma corrected. */
    virtual void setChannels(const uint16_t *) {}
};

namespace ledbus
{
#if ESP_IDF_VERSION_MAJOR >= 5
    typedef NeoEsp32RmtXWs2812xMethod M800;
    typedef NeoEsp32RmtX400KbpsMethod M400;
    typedef NeoEsp32RmtXSk6812Method MSk6812;
    typedef NeoEsp32RmtXWs2805Method MWs2805;
    typedef NeoEsp32RmtXTm1814Method MTm1814;
    typedef NeoEsp32RmtXTm1914Method MTm1914;
#define LEDBUS_ARGS(n, pin) (n), (pin)
#else
    typedef NeoEsp32RmtNWs2812xMethod M800;
    typedef NeoEsp32RmtN400KbpsMethod M400;
    typedef NeoEsp32RmtNSk6812Method MSk6812;
    typedef NeoEsp32RmtNWs2805Method MWs2805;
    typedef NeoEsp32RmtNTm1814Method MTm1814;
    typedef NeoEsp32RmtNTm1914Method MTm1914;
#define LEDBUS_ARGS(n, pin) (n), (pin), NeoBusChannel_0
#endif

    /** RGB on one wire, three bytes per pixel in the order given. */
    template <typename F, typename M>
    class Rgb : public LedBus
    {
    public:
        Rgb(uint16_t n, uint8_t pin) : bus(LEDBUS_ARGS(n, pin)) {}
        void begin() override { bus.Begin(); }
        void set(uint16_t i, const uint8_t c[3], uint8_t) override { bus.SetPixelColor(i, RgbColor(c[0], c[1], c[2])); }
        void show() override { bus.Show(); }
        void clear() override { bus.ClearTo(RgbColor(0)); }
        uint16_t count() const override { return bus.PixelCount(); }
    protected:
        NeoPixelBus<F, M> bus;
    };

    /** RGBW on one wire: the colour bytes in the order given, then white (for TM1814 the
     *  feature puts white first, which is that chip's wire order). */
    template <typename F, typename M>
    class Rgbw : public LedBus
    {
    public:
        Rgbw(uint16_t n, uint8_t pin) : bus(LEDBUS_ARGS(n, pin)) {}
        void begin() override { bus.Begin(); }
        void set(uint16_t i, const uint8_t c[3], uint8_t w) override { bus.SetPixelColor(i, RgbwColor(c[0], c[1], c[2], w)); }
        void show() override { bus.Show(); }
        void clear() override { bus.ClearTo(RgbwColor(0)); }
        uint16_t count() const override { return bus.PixelCount(); }
    protected:
        NeoPixelBus<F, M> bus;
    };

    /** UCS8904: RGBW with 16 bits per channel. 8-bit values are widened (x * 257). */
    class Ucs8904 : public LedBus
    {
    public:
        Ucs8904(uint16_t n, uint8_t pin) : bus(LEDBUS_ARGS(n, pin)) {}
        void begin() override { bus.Begin(); }
        void set(uint16_t i, const uint8_t c[3], uint8_t w) override
        {
            bus.SetPixelColor(i, Rgbw64Color(c[0] * 257u, c[1] * 257u, c[2] * 257u, w * 257u));
        }
        void show() override { bus.Show(); }
        void clear() override { bus.ClearTo(Rgbw64Color(0)); }
        uint16_t count() const override { return bus.PixelCount(); }
    private:
        NeoPixelBus<NeoRgbwUcs8904Feature, M800> bus;
    };

    class Tm1914 : public Rgb<NeoRgbTm1914Feature, MTm1914>
    {
    public:
        Tm1914(uint16_t n, uint8_t pin) : Rgb(n, pin) {}
        // DIN only (the library's default): with the auto switch a static colour, which
        // is not refreshed, would hand the chips over to their backup input.
        void begin() override { bus.Begin(); bus.SetPixelSettings(NeoTm1914Settings(NeoTm1914_Mode_DinOnly)); }
    };

    class Tm1814 : public Rgbw<NeoWrgbTm1814Feature, MTm1814>
    {
    public:
        Tm1814(uint16_t n, uint8_t pin) : Rgbw(n, pin) {}
        // Per-channel current, as WLED sets it (22.5 mA; the chip accepts 6.5 to 38 mA).
        void begin() override { bus.Begin(); bus.SetPixelSettings(NeoTm1814Settings(225, 225, 225, 225)); }
    };

    /** Clocked strip on SPI. P picks the RgbColor that puts the three wire-order bytes
     *  where the feature sends them first, second and third: the order is done in
     *  software (ledtype::toWire), as on the one-wire strips.
     *    P = 0: feature sends R, G, B (WS2801, LPD6803, DotStar RGB)
     *    P = 1: feature sends G, R, B (LPD8806)
     *    P = 2: feature sends B, G, R (P9813; its checksum byte follows the same order) */
    template <typename F, typename M, uint8_t P>
    class Clocked : public LedBus
    {
    public:
        Clocked(uint16_t n, uint8_t data, uint8_t clock, uint32_t hz) : bus(n, clock, data), dataPin(data), clockPin(clock), hz(hz) {}
        void begin() override
        {
            bus.Begin(clockPin, -1, dataPin, -1);
            bus.SetMethodSettings(NeoSpiSettings(hz));
        }
        void set(uint16_t i, const uint8_t c[3], uint8_t) override
        {
            if (P == 1) bus.SetPixelColor(i, RgbColor(c[1], c[0], c[2]));
            else if (P == 2) bus.SetPixelColor(i, RgbColor(c[2], c[1], c[0]));
            else bus.SetPixelColor(i, RgbColor(c[0], c[1], c[2]));
        }
        void show() override { bus.Show(); }
        void clear() override { bus.ClearTo(RgbColor(0)); }
        uint16_t count() const override { return bus.PixelCount(); }
    private:
        NeoPixelBus<F, M> bus;
        uint8_t dataPin, clockPin;
        uint32_t hz;
    };

    /** Analog strip: one LEDC output per channel, the whole strip being one pixel. LEDC
     *  channels 0..n-1 on Arduino 2.x; Arduino 3.x picks them itself. */
    class Pwm : public LedBus
    {
    public:
        Pwm(const int *pins, uint8_t n, uint32_t hz, uint8_t bits) : n(n), bits(bits), hz(hz)
        {
            for (uint8_t i = 0; i < n && i < ledtype::MAX_PINS; i++) pin[i] = (uint8_t)pins[i];
        }
        ~Pwm() override
        {
            for (uint8_t i = 0; i < n; i++)
            {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
                ledcDetach(pin[i]);
#else
                ledcDetachPin(pin[i]);
#endif
                pinMode(pin[i], OUTPUT);
                digitalWrite(pin[i], LOW);
            }
        }
        void begin() override
        {
            for (uint8_t i = 0; i < n; i++)
            {
#if ESP_ARDUINO_VERSION_MAJOR >= 3
                ledcAttach(pin[i], hz, bits);
#else
                ledcSetup(i, hz, bits);
                ledcAttachPin(pin[i], i);
#endif
            }
            clear();
        }
        void set(uint16_t, const uint8_t[3], uint8_t) override {}
        void setChannels(const uint16_t *v) override
        {
            for (uint8_t i = 0; i < n; i++) duty[i] = v[i];
        }
        void show() override
        {
            for (uint8_t i = 0; i < n; i++)
            {
                const uint32_t d = ((uint32_t)duty[i] * ((1u << bits) - 1) + 32767u) / 65535u;
#if ESP_ARDUINO_VERSION_MAJOR >= 3
                ledcWrite(pin[i], d);
#else
                ledcWrite(i, d);
#endif
            }
        }
        void clear() override
        {
            for (uint8_t i = 0; i < ledtype::MAX_PINS; i++) duty[i] = 0;
        }
        uint16_t count() const override { return 1; }
    private:
        uint8_t pin[ledtype::MAX_PINS] = {0};
        uint16_t duty[ledtype::MAX_PINS] = {0};
        uint8_t n, bits;
        uint32_t hz;
    };

#if defined(SOC_LEDC_SUPPORT_XTAL_CLOCK)
    constexpr uint32_t kPwmBaseHz = 9765;      // WLED_PWM_FREQ with the 40 MHz XTAL clock
    constexpr uint32_t kPwmClockHz = 40000000;
#else
    constexpr uint32_t kPwmBaseHz = 19531;     // WLED_PWM_FREQ with the 80 MHz APB clock
    constexpr uint32_t kPwmClockHz = 80000000;
#endif

    /** The bus for a strip type and its pins (pins[0] is the data pin; then the clock, or
     *  PWM channels 2 to 5). speed is the step index (ledtype::effectiveSpeed). nullptr only
     *  when out of memory. */
    inline LedBus *create(uint8_t type, uint16_t n, const int *pins, int speed)
    {
        const uint8_t pin = (uint8_t)pins[0];
        if (ledtype::isClocked(type))
        {
            const uint8_t clk = (uint8_t)pins[1];
            const uint32_t hz = ledtype::clockHz(speed);
            switch (type)
            {
            case ledtype::WS2801: return new (std::nothrow) Clocked<NeoRgbFeature, Ws2801SpiHzMethod, 0>(n, pin, clk, hz);
            case ledtype::LPD8806: return new (std::nothrow) Clocked<Lpd8806GrbFeature, Lpd8806SpiHzMethod, 1>(n, pin, clk, hz);
            case ledtype::LPD6803: return new (std::nothrow) Clocked<Lpd6803RgbFeature, Lpd6803SpiHzMethod, 0>(n, pin, clk, hz);
            case ledtype::P9813: return new (std::nothrow) Clocked<P9813BgrFeature, P9813SpiHzMethod, 2>(n, pin, clk, hz);
            case ledtype::APA102:
            default: return new (std::nothrow) Clocked<DotStarRgbFeature, DotStarSpiHzMethod, 0>(n, pin, clk, hz);
            }
        }
        if (ledtype::isPwm(type))
        {
            const uint32_t hz = ledtype::pwmHz(speed, kPwmBaseHz);
            return new (std::nothrow) Pwm(pins, ledtype::kTypes[type].channels, hz, ledtype::pwmBits(hz, kPwmClockHz));
        }
        switch (type)
        {
        case ledtype::WS2811_400K: return new (std::nothrow) Rgb<NeoRgbFeature, M400>(n, pin);
        case ledtype::SK6812_RGB: return new (std::nothrow) Rgb<NeoRgbFeature, MSk6812>(n, pin);
        case ledtype::TM1914: return new (std::nothrow) Tm1914(n, pin);
        case ledtype::SK6812_RGBW: return new (std::nothrow) Rgbw<NeoRgbwFeature, MSk6812>(n, pin);
        case ledtype::WS2814_RGBW: return new (std::nothrow) Rgbw<NeoRgbwFeature, MWs2805>(n, pin);
        case ledtype::TM1814_RGBW: return new (std::nothrow) Tm1814(n, pin);
        case ledtype::UCS8904_RGBW: return new (std::nothrow) Ucs8904(n, pin);
        case ledtype::WS2812B:
        case ledtype::GS8208:
        default: return new (std::nothrow) Rgb<NeoRgbFeature, M800>(n, pin);
        }
    }
} // namespace ledbus

#endif // LED_STRIP
