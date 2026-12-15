#pragma once

// Audio analysis for the music-reactive LED effects (SP803E, -D AUDIO_REACTIVE).
//
// Pure C++11: no Arduino, no I/O, so the maths is tested on the host with
// synthetic signals (tools/test_audio_reactive.cpp). The firmware side that
// owns the ADC and the task lives in AudioInput.h / AudioInput.cpp.
//
// One block is 200 raw samples at 10 kHz (20 ms, 50 analysis frames a second).
// Per block it produces:
//   - a smoothed volume (0..1) and an unsmoothed one,
//   - three bands (bass / mid / treble) from seven Goertzel bins,
//   - a beat counter and a pulse that decays after each beat.
// An analog microphone sits on a DC bias near mid-scale and carries noise, so
// the DC is tracked and removed, a noise floor follows the quiet moments, and a
// slowly decaying peak makes the scale adapt to the room (an automatic gain).
// A fixed minimum range keeps silence from being amplified into full scale.
#include <stdint.h>
#include <math.h>

namespace audio
{
    constexpr uint16_t kSampleRateHz = 10000;
    constexpr uint16_t kBlockSamples = 200;
    constexpr uint16_t kBlockMs = 20;
    constexpr uint8_t kBandCount = 3;
    /** Sensitivity setting: 0..255, 128 = neutral (x1), 0 = x0.25, 255 = about x4. */
    constexpr uint8_t kSensitivityDefault = 128;

    inline float gainFromSensitivity(uint8_t s)
    {
        return powf(2.f, ((int)s - 128) / 64.f);
    }

    /** What the effects read: a snapshot of the last analysed block. */
    struct Frame
    {
        /** A block was analysed recently. Cleared by the owner when the sampler stalls. */
        bool valid = false;
        /** The signal rose above the noise floor in the last couple of seconds. */
        bool active = false;
        float level = 0.f;          // smoothed volume, 0..1
        float inst = 0.f;           // volume of the last block, 0..1
        float band[kBandCount] = {0.f, 0.f, 0.f}; // bass, mid, treble, 0..1
        float pulse = 0.f;          // 1 at a beat, decays towards 0
        uint8_t beatSeq = 0;        // +1 on every beat (wraps)
    };

    /** What the panel shows to check the microphone and its pin: raw units, not normalised. */
    struct Diagnostics
    {
        float dc = 0.f;        // mean raw ADC count (mid-scale is about 2000)
        float rms = 0.f;       // AC volume of the last block, in ADC counts
        float noise = 0.f;     // the tracked noise floor, in ADC counts
        float peak = 0.f;      // the adaptive peak, in ADC counts above the floor
    };

    /** Follows the noise floor of a magnitude and scales it against an adaptive peak. */
    class Tracker
    {
    public:
        /** The magnitude above the tracked noise floor (same unit as x). The floor follows the
         *  quietest moments, which sit below the typical noise level, so `margin` lifts it. */
        float above(float x, float margin = 1.f)
        {
            if (!_init)
            {
                _floor = x;
                _init = true;
            }
            // Down fast (a quiet moment is the floor), up very slowly (music is not noise).
            _floor += (x - _floor) * (x < _floor ? (float)kFloorDown : (float)kFloorUp);
            const float v = x - _floor * margin;
            return v > 0.f ? v : 0.f;
        }

        /** v against the peak seen lately, never against less than minRange. */
        float scaled(float v, float minRange)
        {
            _peak = fmaxf(v, _peak * kPeakDecay);
            return v / fmaxf(_peak, minRange);
        }

        float floorValue() const { return _floor; }
        float peakValue() const { return _peak; }

    private:
        static constexpr float kFloorDown = 0.25f;
        static constexpr float kFloorUp = 0.00015f; // about 130 s at 50 frames a second
        static constexpr float kPeakDecay = 0.9985f; // about 13 s
        float _floor = 0.f, _peak = 0.f;
        bool _init = false;
    };

    class Analyzer
    {
    public:
        Analyzer() { reset(); }

        void reset()
        {
            for (int k = 0; k < kBins; k++) _coeff[k] = 2.f * cosf(6.2831853f * binHz(k) / kSampleRateHz);
            _dc = 0.f;
            _blocks = 0;
            _levelT = Tracker();
            for (auto &t : _bandT) t = Tracker();
            _smooth = _avg = 0.f;
            _sinceBeat = 1000;
            _hold = 0;
            _frame = Frame();
            _diag = Diagnostics();
        }

        void setSensitivity(uint8_t s) { _gain = gainFromSensitivity(s); }

        /** Analyse one block of raw 12-bit ADC counts (any length >= 1). */
        void processBlock(const uint16_t *raw, uint16_t n)
        {
            if (raw == nullptr || n == 0) return;
            float sum = 0.f;
            for (uint16_t i = 0; i < n; i++) sum += raw[i];
            const float mean = sum / n;
            // About 0.2 s: follows a drifting bias, leaves the bass alone.
            _dc = _blocks == 0 ? mean : _dc + (mean - _dc) * 0.1f;

            float s1[kBins], s2[kBins];
            for (int k = 0; k < kBins; k++) s1[k] = s2[k] = 0.f;
            float sq = 0.f;
            for (uint16_t i = 0; i < n; i++)
            {
                const float x = raw[i] - _dc;
                sq += x * x;
                for (int k = 0; k < kBins; k++)
                {
                    const float s0 = x + _coeff[k] * s1[k] - s2[k];
                    s2[k] = s1[k];
                    s1[k] = s0;
                }
            }
            const float rms = sqrtf(sq / n);

            // Tone amplitude of each bin, as an rms so it compares with the volume.
            float bandRms[kBandCount] = {0.f, 0.f, 0.f};
            for (int k = 0; k < kBins; k++)
            {
                const float p = s1[k] * s1[k] + s2[k] * s2[k] - _coeff[k] * s1[k] * s2[k];
                const float amp = 2.f * sqrtf(p > 0.f ? p : 0.f) / n;
                bandRms[binBand(k)] += amp * amp * 0.5f;
            }

            const float vol = _levelT.above(rms, kNoiseMargin);
            const float inst = clamp01(_levelT.scaled(vol, kMinRange) * _gain);
            _smooth += (inst - _smooth) * (inst > _smooth ? (float)kAttack : (float)kRelease);

            Frame f;
            for (int b = 0; b < kBandCount; b++)
            {
                const float bv = _bandT[b].above(sqrtf(bandRms[b]));
                f.band[b] = clamp01(_bandT[b].scaled(bv, kBandMinRange) * _gain);
            }

            if (vol * _gain >= kGate) _hold = kHoldBlocks;
            else if (_hold > 0) _hold--;
            const bool active = _hold > 0;

            // Beat: the volume and the bass jump above their recent average.
            const float onset = 0.5f * inst + 0.5f * f.band[0];
            if (_sinceBeat < 1000) _sinceBeat++;
            bool beat = false;
            if (active && _blocks >= kWarmup && onset > kBeatMin && onset > _avg * kBeatRatio + kBeatOffset &&
                _sinceBeat >= kRefractory)
            {
                beat = true;
                _sinceBeat = 0;
            }
            _avg += (onset - _avg) * 0.05f;

            const float pulse = _frame.pulse * kPulseDecay;
            f.valid = true;
            f.active = active;
            f.level = f.active ? _smooth : 0.f;
            f.inst = f.active ? inst : 0.f;
            if (!f.active) for (auto &b : f.band) b = 0.f;
            f.pulse = beat ? clamp01(0.5f + onset) : pulse;
            f.beatSeq = _frame.beatSeq + (beat ? 1 : 0);
            _frame = f;
            _blocks++;

            _diag.dc = _dc;
            _diag.rms = rms;
            _diag.noise = _levelT.floorValue() * kNoiseMargin;
            _diag.peak = _levelT.peakValue();
        }

        const Frame &frame() const { return _frame; }
        const Diagnostics &diagnostics() const { return _diag; }
        uint32_t blocks() const { return _blocks; }

    private:
        // 100 and 150 Hz (bass), 600, 1200 and 2000 Hz (mid), 3000 and 4000 Hz (treble):
        // all multiples of the 50 Hz bin width of a 200-sample block at 10 kHz.
        static constexpr int kBins = 7;
        static uint16_t binHz(int k)
        {
            static const uint16_t hz[kBins] = {100, 150, 600, 1200, 2000, 3000, 4000};
            return hz[k];
        }
        static uint8_t binBand(int k)
        {
            static const uint8_t band[kBins] = {0, 0, 1, 1, 1, 2, 2};
            return band[k];
        }
        // Counts of rms above the noise floor that fill the scale when the room is quiet,
        // and the least that counts as a signal at all. Set from the SP803E's own microphone,
        // which idles at an rms of about 85 counts (floor tracked at about 65) and reads
        // 400..500 on a clap.
        static constexpr float kNoiseMargin = 1.5f;
        static constexpr float kMinRange = 120.f;
        static constexpr float kBandMinRange = 40.f;
        static constexpr float kGate = 25.f;
        static constexpr float kAttack = 0.7f, kRelease = 0.12f;
        static constexpr uint32_t kWarmup = 10;
        static constexpr float kBeatMin = 0.3f, kBeatRatio = 1.5f, kBeatOffset = 0.1f;
        static constexpr uint16_t kRefractory = 10; // 200 ms
        static constexpr uint16_t kHoldBlocks = 100; // 2 s
        static constexpr float kPulseDecay = 0.8f;

        static float clamp01(float x) { return x < 0.f ? 0.f : (x > 1.f ? 1.f : x); }

        float _coeff[kBins];
        float _dc = 0.f, _gain = 1.f;
        uint32_t _blocks = 0;
        Tracker _levelT, _bandT[kBandCount];
        float _smooth = 0.f, _avg = 0.f;
        uint16_t _sinceBeat = 1000, _hold = 0;
        Frame _frame;
        Diagnostics _diag;
    };
} // namespace audio
