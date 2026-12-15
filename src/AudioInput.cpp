#include "Features.h"
#ifdef AUDIO_REACTIVE

#include "AudioInput.h"
#include <Arduino.h>
#include <driver/i2s.h>
#include <driver/adc.h>

namespace
{
    constexpr i2s_port_t kPort = I2S_NUM_0;
    constexpr uint32_t kStaleMs = 250;
    constexpr int kDecimate = 2;

    audio::Analyzer analyzer;
    portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
    audio::Frame shared;
    audio::Diagnostics sharedDiag;
    volatile uint32_t lastBlockMs = 0;
    volatile uint16_t rateHz = 0;
    volatile uint8_t sensitivity = audio::kSensitivityDefault;
    volatile bool wantRun = false;
    volatile bool taskAlive = false;
    bool installed = false;
    TaskHandle_t task = nullptr;

    constexpr adc1_channel_t micChannel()
    {
        return SP803E_MIC_PIN == 36 ? ADC1_CHANNEL_0
             : SP803E_MIC_PIN == 37 ? ADC1_CHANNEL_1
             : SP803E_MIC_PIN == 38 ? ADC1_CHANNEL_2
             : SP803E_MIC_PIN == 39 ? ADC1_CHANNEL_3
             : SP803E_MIC_PIN == 32 ? ADC1_CHANNEL_4
             : SP803E_MIC_PIN == 33 ? ADC1_CHANNEL_5
             : SP803E_MIC_PIN == 34 ? ADC1_CHANNEL_6
             :                        ADC1_CHANNEL_7;
    }

    void samplerTask(void *)
    {
        uint16_t block[audio::kBlockSamples];
        uint16_t fill = 0;
        uint32_t pairSum = 0;
        int pairCount = 0;
        uint8_t lastSens = sensitivity;
        analyzer.reset();
        analyzer.setSensitivity(lastSens);
        uint32_t windowStart = millis(), windowSamples = 0;
        while (wantRun)
        {
            uint16_t buf[100];
            size_t got = 0;
            // The wait is on the DMA's queue, so the task sleeps between blocks.
            if (i2s_read(kPort, buf, sizeof(buf), &got, pdMS_TO_TICKS(100)) != ESP_OK) got = 0;
            const size_t n = got / sizeof(uint16_t);
            windowSamples += n;
            for (size_t i = 0; i < n; i++)
            {
                // The built-in ADC puts the channel number in the top four bits.
                pairSum += buf[i] & 0x0FFF;
                if (++pairCount < kDecimate) continue;
                block[fill++] = (uint16_t)(pairSum / kDecimate);
                pairSum = 0;
                pairCount = 0;
                if (fill < audio::kBlockSamples) continue;
                fill = 0;
                if (sensitivity != lastSens)
                {
                    lastSens = sensitivity;
                    analyzer.setSensitivity(lastSens);
                }
                analyzer.processBlock(block, audio::kBlockSamples);
                portENTER_CRITICAL(&lock);
                shared = analyzer.frame();
                sharedDiag = analyzer.diagnostics();
                lastBlockMs = millis();
                portEXIT_CRITICAL(&lock);
            }
            const uint32_t now = millis();
            if (now - windowStart >= 1000)
            {
                rateHz = (uint16_t)((uint64_t)windowSamples * 1000 / (now - windowStart));
                windowStart = now;
                windowSamples = 0;
            }
        }
        taskAlive = false;
        vTaskDelete(nullptr);
    }
}

namespace audioin
{
    bool start()
    {
        if (wantRun) return true;
        i2s_config_t cfg = {};
        cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_RX | I2S_MODE_ADC_BUILT_IN);
        // The built-in ADC mode does not go below about 20 kHz on the SP803E: asking for
        // 10 kHz and for 5 kHz both delivered 20.3..21 kHz. So 20 kHz is asked for and the
        // task averages sample pairs (a crude low-pass) down to the analyser's 10 kHz.
        // status().rateHz reports what the DMA really delivers.
        cfg.sample_rate = audio::kSampleRateHz * kDecimate;
        cfg.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
        cfg.channel_format = I2S_CHANNEL_FMT_ONLY_LEFT;
        cfg.communication_format = I2S_COMM_FORMAT_STAND_MSB;
        cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
        // 12 x 200 samples = 240 ms of slack: the I2S interrupt is not in IRAM, so a flash write
        // (config, NVS) or a TLS handshake can hold it off for tens of ms, and a short ring
        // lost whole seconds of samples during the boot of the board.
        cfg.dma_buf_count = 12;
        cfg.dma_buf_len = 200;
        cfg.use_apll = false;
        if (i2s_driver_install(kPort, &cfg, 0, nullptr) != ESP_OK) return false;
        installed = true;
        adc1_config_width(ADC_WIDTH_BIT_12);
        adc1_config_channel_atten(micChannel(), ADC_ATTEN_DB_11);
        if (i2s_set_adc_mode(ADC_UNIT_1, micChannel()) != ESP_OK || i2s_adc_enable(kPort) != ESP_OK)
        {
            i2s_driver_uninstall(kPort);
            installed = false;
            return false;
        }
        rateHz = 0;
        lastBlockMs = 0;
        portENTER_CRITICAL(&lock);
        shared = audio::Frame();
        portEXIT_CRITICAL(&lock);
        wantRun = true;
        taskAlive = true;
        // Core 0, with the Wi-Fi stack. On core 1 (where the Arduino loop runs) the task was
        // held off for 100 ms and more at a time once the network was up, and the DMA ring
        // overflowed (measured on the SP803E: about 3,000 of 20,000 samples a second got through);
        // on core 0 it gets all of them, and the analysis costs about 0.4 ms every 20 ms.
        if (xTaskCreatePinnedToCore(samplerTask, "audio", 4096, nullptr, 4, &task, 0) != pdPASS)
        {
            wantRun = false;
            taskAlive = false;
            i2s_adc_disable(kPort);
            i2s_driver_uninstall(kPort);
            installed = false;
            return false;
        }
        return true;
    }

    void stop()
    {
        if (!wantRun && !installed) return;
        wantRun = false;
        for (int i = 0; i < 50 && taskAlive; i++) delay(10);
        if (installed)
        {
            i2s_adc_disable(kPort);
            i2s_driver_uninstall(kPort);
            installed = false;
        }
        task = nullptr;
    }

    bool running() { return wantRun; }
    void setSensitivity(uint8_t s) { sensitivity = s; }

    bool read(audio::Frame &out)
    {
        portENTER_CRITICAL(&lock);
        out = shared;
        const uint32_t last = lastBlockMs;
        portEXIT_CRITICAL(&lock);
        if (!wantRun || last == 0 || millis() - last > kStaleMs)
        {
            out = audio::Frame();
            return false;
        }
        out.valid = true;
        return true;
    }

    Status status()
    {
        Status s;
        s.running = wantRun;
        s.rateHz = rateHz;
        portENTER_CRITICAL(&lock);
        s.diag = sharedDiag;
        s.frame = shared;
        portEXIT_CRITICAL(&lock);
        return s;
    }
}
#endif
