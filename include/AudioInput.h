#pragma once

// Microphone input for the music-reactive LED effects. Only built with
// -D AUDIO_REACTIVE (the SP803E env); every other build never sees this file.
//
// The ADC is read by the I2S peripheral's built-in ADC mode through DMA, so
// sampling costs no CPU and no timer interrupt; a small low-priority task
// takes one 200-sample block every 20 ms and runs audio::Analyzer on it. ADC1
// only: ADC2 belongs to Wi-Fi.
#ifdef AUDIO_REACTIVE
#include "AudioReactive.h"

// The microphone's analog pin on the SP803E. Confirmed on one board by sweeping
// ADC1: GPIO36 sits at a mid-scale bias and moves with sound (see the PR); a
// board that wires it elsewhere only needs this line (any ADC1 pin, 32..39).
#ifndef SP803E_MIC_PIN
#define SP803E_MIC_PIN 36
#endif
static_assert(SP803E_MIC_PIN >= 32 && SP803E_MIC_PIN <= 39, "the microphone must be on an ADC1 pin (GPIO32..39)");

namespace audioin
{
    /** What the panel shows to check the microphone. */
    struct Status
    {
        bool running = false;
        uint16_t rateHz = 0; // measured, over the last second
        int pin = SP803E_MIC_PIN;
        audio::Diagnostics diag;
        audio::Frame frame;
    };

    /** Start sampling (idempotent). False if the driver could not be installed. */
    bool start();
    /** Stop sampling and give the I2S and ADC back (idempotent). */
    void stop();
    bool running();
    void setSensitivity(uint8_t s);
    /** The latest frame; false (and valid=false) when the sampler is not delivering. */
    bool read(audio::Frame &out);
    Status status();
}
#endif
