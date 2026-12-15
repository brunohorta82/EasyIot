// Host test for the music-reactive LED effects (SP803E, -D AUDIO_REACTIVE):
// the analyser (include/AudioReactive.h) on synthetic signals, and the five
// effects (include/LedEffects.h) on synthetic frames.
//   g++ -std=c++11 -Wall -Wextra -Werror -O1 -DAUDIO_REACTIVE -I include tools/test_audio_reactive.cpp
#include "../include/LedEffects.h"
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, ...)                                  \
    do                                                    \
    {                                                     \
        if (!(cond))                                      \
        {                                                 \
            printf("FAILED line %d: ", __LINE__);         \
            printf(__VA_ARGS__);                          \
            printf("\n");                                 \
            failures++;                                   \
        }                                                 \
    } while (0)

// ---- synthetic microphone ----
struct Mic
{
    audio::Analyzer an;
    uint32_t n = 0;
    uint32_t rng = 12345u;
    int beats = 0;
    uint8_t lastSeq = 0;
    int lastBeatBlock = -100, minGap = 1000, block = 0;

    float noise(float amp)
    {
        rng = rng * 1664525u + 1013904223u;
        return ((rng >> 8) & 0xFFFF) / 65535.f * 2.f * amp - amp;
    }

    // Feed `seconds` of a signal: a sum of one tone and noise on a DC bias.
    // burst*: gate the tone on for burstOn ms every burstPeriod ms (0 = steady).
    void feed(float seconds, float hz, float amp, float noiseAmp, float dc = 2048.f, int burstPeriodMs = 0, int burstOnMs = 0)
    {
        const int blocks = (int)(seconds * 1000 / audio::kBlockMs);
        for (int b = 0; b < blocks; b++)
        {
            uint16_t raw[audio::kBlockSamples];
            for (int i = 0; i < audio::kBlockSamples; i++, n++)
            {
                const float tMs = n * 1000.f / audio::kSampleRateHz;
                bool on = true;
                if (burstPeriodMs > 0) on = fmodf(tMs, (float)burstPeriodMs) < burstOnMs;
                float v = dc + noise(noiseAmp);
                if (on && amp > 0.f) v += amp * sinf(6.2831853f * hz * n / audio::kSampleRateHz);
                if (v < 0.f) v = 0.f;
                if (v > 4095.f) v = 4095.f;
                raw[i] = (uint16_t)(v + 0.5f);
            }
            an.processBlock(raw, audio::kBlockSamples);
            const audio::Frame &f = an.frame();
            if (f.beatSeq != lastSeq)
            {
                beats += (uint8_t)(f.beatSeq - lastSeq);
                const int gap = block - lastBeatBlock;
                if (gap < minGap) minGap = gap;
                lastBeatBlock = block;
                lastSeq = f.beatSeq;
            }
            block++;
        }
    }
};

static void testGainMapping()
{
    CHECK(fabsf(audio::gainFromSensitivity(128) - 1.f) < 1e-4f, "neutral gain");
    CHECK(fabsf(audio::gainFromSensitivity(0) - 0.25f) < 1e-3f, "min gain %f", audio::gainFromSensitivity(0));
    CHECK(audio::gainFromSensitivity(255) > 3.8f && audio::gainFromSensitivity(255) < 4.1f, "max gain");
}

static void testSilence()
{
    // A quiet room on the usual mid-scale bias, with a little ADC noise.
    for (float dc : {2048.f, 1400.f, 3000.f})
    {
        Mic m;
        m.feed(30, 0, 0, 3, dc);
        const audio::Frame &f = m.an.frame();
        CHECK(!f.active, "silence is not active (dc %.0f)", dc);
        CHECK(f.level < 0.05f && f.inst < 0.05f, "silent level %.3f", f.level);
        CHECK(f.band[0] < 0.05f && f.band[1] < 0.05f && f.band[2] < 0.05f, "silent bands");
        CHECK(m.beats == 0, "no beats in silence, got %d", m.beats);
        CHECK(fabsf(m.an.diagnostics().dc - dc) < 3.f, "dc tracked: %.1f", m.an.diagnostics().dc);
    }
}

static void testAbsentMic()
{
    // A pin stuck at 0 or at full scale, or a dead (flat) line: no NaN, no signal.
    for (float dc : {0.f, 4095.f, 2048.f})
    {
        Mic m;
        m.feed(20, 0, 0, 0, dc);
        const audio::Frame &f = m.an.frame();
        CHECK(!f.active && f.level == f.level && f.level < 0.01f, "flat line at %.0f", dc);
        CHECK(m.beats == 0, "flat line has no beats");
    }
    audio::Analyzer a;
    a.processBlock(nullptr, 10);
    a.processBlock((const uint16_t *)"", 0);
    CHECK(a.blocks() == 0, "null and empty blocks are ignored");
}

static void testTones()
{
    struct Case { float hz; int band; };
    const Case cases[] = {{100, 0}, {150, 0}, {1200, 1}, {2000, 1}, {4000, 2}};
    for (const Case &c : cases)
    {
        Mic m;
        m.feed(3, 0, 0, 3);              // a quiet start, as in a room
        m.feed(6, c.hz, 400, 3);
        const audio::Frame &f = m.an.frame();
        CHECK(f.active, "%.0f Hz is active", c.hz);
        CHECK(f.level > 0.6f, "%.0f Hz level %.2f", c.hz, f.level);
        for (int b = 0; b < 3; b++)
            if (b != c.band)
                CHECK(f.band[c.band] > f.band[b] + 0.3f, "%.0f Hz: band %d (%.2f) should beat band %d (%.2f)", c.hz, c.band, f.band[c.band], b, f.band[b]);
    }
}

static void testSteadyLoudNoBeats()
{
    Mic m;
    m.feed(2, 0, 0, 3);
    m.feed(20, 440, 600, 3);
    // One onset at the start is expected; a steady tone must not keep beating.
    CHECK(m.beats <= 4, "steady tone beats: %d", m.beats);
    const int before = m.beats;
    m.feed(10, 440, 600, 3);
    CHECK(m.beats == before, "no beats once the tone is steady (%d -> %d)", before, m.beats);
}

static void testBursts()
{
    // 120 bpm: 80 ms of 200 Hz every 500 ms, over a quiet room, for 20 s: 40 beats.
    Mic m;
    m.feed(3, 0, 0, 3);
    const int base = m.beats;
    m.feed(20, 200, 700, 3, 2048.f, 500, 80);
    const int got = m.beats - base;
    CHECK(got >= 34 && got <= 42, "120 bpm bursts: %d beats of 40", got);
    CHECK(m.minGap >= 10, "beats are at least 200 ms apart (min gap %d blocks)", m.minGap);

    // Faster than the refractory window: 8 bursts a second cannot give 8 beats a second.
    Mic fast;
    fast.feed(3, 0, 0, 3);
    const int b0 = fast.beats;
    fast.feed(10, 200, 700, 3, 2048.f, 125, 30);
    CHECK(fast.beats - b0 <= 52, "refractory limits the rate (%d in 10 s)", fast.beats - b0);

    // Between beats the pulse decays towards zero.
    Mic p;
    p.feed(3, 0, 0, 3);
    p.feed(1, 200, 700, 3, 2048.f, 1000, 100);
    p.feed(1.5f, 0, 0, 3);
    CHECK(p.an.frame().pulse < 0.2f, "pulse decays: %.2f", p.an.frame().pulse);
}

static void testAutomaticGain()
{
    // After a loud passage a quieter one reads lower, then the scale adapts.
    Mic m;
    m.feed(2, 0, 0, 3);
    m.feed(8, 440, 800, 3);
    const float loud = m.an.frame().level;
    m.feed(1.5f, 440, 300, 3);
    const float quiet = m.an.frame().level;
    CHECK(loud > 0.8f && quiet < loud * 0.6f && quiet > 0.1f, "loud %.2f then quiet %.2f", loud, quiet);
    m.feed(60, 440, 300, 3);
    CHECK(m.an.frame().level > 0.45f, "the scale adapts to the quiet room: %.2f", m.an.frame().level);
}

static void testSensitivity()
{
    float lvl[3];
    const uint8_t sens[3] = {0, 128, 255};
    for (int k = 0; k < 3; k++)
    {
        Mic m;
        m.an.setSensitivity(sens[k]);
        m.feed(3, 0, 0, 3);
        m.feed(3, 440, 70, 3); // a faint sound: about 50 counts rms
        lvl[k] = m.an.frame().level;
    }
    CHECK(lvl[0] < lvl[1] && lvl[1] < lvl[2], "sensitivity orders the level: %.2f %.2f %.2f", lvl[0], lvl[1], lvl[2]);
    CHECK(lvl[2] > 0.7f && lvl[0] < 0.3f, "range %.2f..%.2f", lvl[0], lvl[2]);
}

static void testNoiseFloor()
{
    // Steady broadband noise (a hissy mic) is learnt as the floor, and a clap still stands out.
    Mic m;
    m.feed(25, 0, 0, 150);
    CHECK(m.an.frame().level < 0.25f, "steady noise level %.2f", m.an.frame().level);
    CHECK(m.beats <= 1, "steady noise does not beat (%d)", m.beats);
    m.feed(0.4f, 300, 1500, 150);
    CHECK(m.an.frame().active && m.an.frame().level > 0.6f, "a clap over the noise: %.2f", m.an.frame().level);
}

// ---- effects ----
static led::Engine makeEngine(led::Effect fx, uint8_t palette, int n = 60)
{
    led::Engine e;
    e.resize(n);
    e.set(fx, led::RGB(255, 40, 0), palette, 128, 128, false, false, led::RGB(0, 0, 0), led::RGB(255, 255, 255), 1, 0, 0);
    return e;
}

static int lit(const led::Engine &e, int from, int to, int minSum = 40)
{
    int c = 0;
    for (int i = from; i < to; i++)
    {
        const led::RGB &p = e.pixels()[i];
        if (p.r + p.g + p.b >= minSum) c++;
    }
    return c;
}

static int brightness(const led::Engine &e)
{
    int s = 0;
    for (const led::RGB &p : e.pixels()) s += p.r + p.g + p.b;
    return s;
}

static void run(led::Engine &e, audio::Frame f, int frames, uint32_t &t)
{
    for (int i = 0; i < frames; i++)
    {
        t += 20;
        e.setAudio(f);
        e.update(t);
    }
}

static void testEffects()
{
    const led::Effect fxs[] = {led::FX_VU_BAR, led::FX_BEAT_PULSE, led::FX_SPECTRUM, led::FX_SOUND_SPARKLE, led::FX_SOUND_WAVE};
    CHECK(led::FX_VU_BAR == 31, "the first audio id is 31, so no existing id moved (%d)", (int)led::FX_VU_BAR);
    CHECK(led::FX_COUNT == 36, "31 old effects + 5 audio ones");
    CHECK(strcmp(led::kEffectNames[led::FX_TWINKLECAT], "TwinkleCat") == 0, "old names stay");
    for (led::Effect fx : fxs)
        for (uint8_t pal : {0, 1, 5, 20, 42, 46, 47, 48})
        {
            if (pal >= led::PAL_COUNT) continue;
            for (int n : {1, 2, 3, 7, 60, 300})
            {
                led::Engine e = makeEngine(fx, pal, n);
                uint32_t t = 1000;
                audio::Frame f;
                f.valid = f.active = true;
                f.level = 0.7f;
                f.band[0] = 0.9f; f.band[1] = 0.4f; f.band[2] = 0.2f;
                for (int i = 0; i < 60; i++)
                {
                    f.beatSeq += (i % 10 == 0);
                    f.pulse = (i % 10 == 0) ? 1.f : f.pulse * 0.8f;
                    run(e, f, 1, t);
                }
            }
        }

    // No signal: the calm idle wash. Dim, never dark, and the same with or without a mic.
    for (led::Effect fx : fxs)
    {
        led::Engine silent = makeEngine(fx, 0), absent = makeEngine(fx, 0);
        uint32_t t = 1000, t2 = 1000;
        audio::Frame quiet;
        quiet.valid = true; // analysing, but nothing above the floor
        run(silent, quiet, 50, t);
        run(absent, audio::Frame(), 50, t2); // sampler not delivering
        const int bs = brightness(silent);
        CHECK(bs > 0, "%s idles lit", led::kEffectNames[fx]);
        CHECK(bs < 60 * 3 * 255 / 4, "%s idles calmly, not at full", led::kEffectNames[fx]);
        CHECK(bs == brightness(absent), "%s: silence and no mic look the same", led::kEffectNames[fx]);
    }

    uint32_t t = 1000;
    audio::Frame f;
    f.valid = f.active = true;

    // VU bar: the lit length follows the level.
    {
        led::Engine e = makeEngine(led::FX_VU_BAR, 0);
        f.level = 1.f;
        run(e, f, 5, t);
        CHECK(lit(e, 0, 60) >= 58, "full bar lights %d", lit(e, 0, 60));
        f.level = 0.5f;
        run(e, f, 60, t);
        const int half = lit(e, 0, 60);
        CHECK(half >= 27 && half <= 33, "half bar lights %d", half);
        CHECK(lit(e, 0, 20) == 20 && lit(e, 40, 60) <= 2, "bar grows from the start");
    }
    // Beat pulse: a beat flashes the strip, then it settles.
    {
        led::Engine e = makeEngine(led::FX_BEAT_PULSE, 0);
        f.level = 0.3f;
        f.pulse = 0.f;
        run(e, f, 30, t);
        const int calm = brightness(e);
        f.beatSeq++;
        f.pulse = 1.f;
        run(e, f, 1, t);
        const int flash = brightness(e);
        run(e, f, 40, t);
        const int after = brightness(e);
        CHECK(flash > calm * 2, "beat flash %d vs calm %d", flash, calm);
        CHECK(after < flash / 2, "the flash decays (%d -> %d)", flash, after);
    }
    // Spectrum: bass lights the first third, treble the last.
    {
        led::Engine e = makeEngine(led::FX_SPECTRUM, 0);
        f.level = 0.5f;
        f.band[0] = 1.f; f.band[1] = 0.f; f.band[2] = 0.f;
        run(e, f, 3, t);
        CHECK(lit(e, 0, 20) >= 14 && lit(e, 20, 60) <= 2, "bass only: %d/%d", lit(e, 0, 20), lit(e, 20, 60));
        f.band[0] = 0.f; f.band[2] = 1.f;
        run(e, f, 3, t);
        CHECK(lit(e, 40, 60) >= 14 && lit(e, 0, 40) <= 2, "treble only: %d/%d", lit(e, 40, 60), lit(e, 0, 40));
    }
    // Sparkle: loud sound lights more pixels than a faint one.
    {
        led::Engine a = makeEngine(led::FX_SOUND_SPARKLE, 0), b = makeEngine(led::FX_SOUND_SPARKLE, 0);
        uint32_t ta = 1000, tb = 1000;
        audio::Frame loud = f, faint = f;
        loud.level = 1.f;
        faint.level = 0.1f;
        int sa = 0, sb = 0;
        for (int i = 0; i < 100; i++)
        {
            run(a, loud, 1, ta); run(b, faint, 1, tb);
            sa += lit(a, 0, 60, 600); sb += lit(b, 0, 60, 600);
        }
        CHECK(sa > sb * 3, "sparkles scale with the level (%d vs %d)", sa, sb);
    }
    // Sound wave: louder is brighter.
    {
        led::Engine a = makeEngine(led::FX_SOUND_WAVE, 0), b = makeEngine(led::FX_SOUND_WAVE, 0);
        uint32_t ta = 1000, tb = 1000;
        audio::Frame loud = f, faint = f;
        loud.level = 1.f; faint.level = 0.2f;
        run(a, loud, 20, ta); run(b, faint, 20, tb);
        CHECK(brightness(a) > brightness(b) * 2, "wave brightness follows the level");
    }
    // Switching from a stale beat counter does not flash.
    {
        led::Engine e;
        e.resize(60);
        f.beatSeq = 77;
        e.setAudio(f);
        e.set(led::FX_BEAT_PULSE, led::RGB(255, 40, 0), 0, 128, 128);
        f.pulse = 0.f; f.level = 0.f;
        uint32_t t3 = 1000;
        run(e, f, 3, t3);
        CHECK(brightness(e) < 60 * 3 * 255 / 4, "no flash from an old beat counter");
    }
}

int main()
{
    testGainMapping();
    testSilence();
    testAbsentMic();
    testTones();
    testSteadyLoudNoBeats();
    testBursts();
    testAutomaticGain();
    testSensitivity();
    testNoiseFloor();
    testEffects();
    if (failures)
    {
        printf("%d check(s) failed\n", failures);
        return 1;
    }
    printf("audio reactive: all checks passed\n");
    return 0;
}
