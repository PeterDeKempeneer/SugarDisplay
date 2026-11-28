#include "audio_alerts.h"
#include "board_config.h"

#include <math.h>
#include <algorithm>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/queue.h>

#if HAS_I2S_AUDIO
#include <driver/i2s.h>
#endif

AudioAlerts audioAlerts;

struct SoundRequest {
    AlertSoundType type;
    uint8_t volumePct;
};

static QueueHandle_t soundQueue = nullptr;
static constexpr uint32_t SAMPLE_RATE = 16000;

void AudioAlerts::begin() {
#if HAS_I2S_AUDIO
    i2s_config_t i2sConfig = {};
    i2sConfig.mode = static_cast<i2s_mode_t>(I2S_MODE_MASTER | I2S_MODE_TX);
    i2sConfig.sample_rate = SAMPLE_RATE;
    i2sConfig.bits_per_sample = I2S_BITS_PER_SAMPLE_16BIT;
    i2sConfig.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    i2sConfig.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    i2sConfig.intr_alloc_flags = ESP_INTR_FLAG_LEVEL1;
    i2sConfig.dma_buf_count = 6;
    i2sConfig.dma_buf_len = 256;
    i2sConfig.use_apll = false;
    i2sConfig.tx_desc_auto_clear = true;

    i2s_pin_config_t pinConfig = {};
    pinConfig.bck_io_num   = I2S_BCLK_PIN;
    pinConfig.ws_io_num    = I2S_LRC_PIN;
    pinConfig.data_out_num = I2S_DOUT_PIN;
    pinConfig.data_in_num  = I2S_PIN_NO_CHANGE;

    if (i2s_driver_install(I2S_NUM_0, &i2sConfig, 0, nullptr) == ESP_OK &&
        i2s_set_pin(I2S_NUM_0, &pinConfig) == ESP_OK) {
        i2s_zero_dma_buffer(I2S_NUM_0);
        _initialized = true;
        soundQueue = xQueueCreate(4, sizeof(SoundRequest));
        xTaskCreatePinnedToCore(audioTask, "audioTask", 3072, this, 1, nullptr, 0);
        Serial.println("[AUDIO] I2S speaker ready");
    } else {
        Serial.println("[AUDIO] I2S init failed (continuing without audio)");
    }
#endif
}

void AudioAlerts::play(AlertSoundType type, uint8_t volumePct) {
#if HAS_I2S_AUDIO
    if (!_initialized || !soundQueue || type == AlertSoundType::NONE) return;
    SoundRequest req{type, static_cast<uint8_t>(constrain(volumePct, 10, 100))};
    xQueueSend(soundQueue, &req, 0);
#else
    (void)type;
    (void)volumePct;
#endif
}

void AudioAlerts::snooze(uint32_t durationMs) {
    _snoozeUntilMs = millis() + durationMs;
}

void AudioAlerts::clearSnooze() {
    _snoozeUntilMs = 0;
}

bool AudioAlerts::isSnoozed() const {
    if (_snoozeUntilMs == 0) return false;
    return static_cast<int32_t>(_snoozeUntilMs - millis()) > 0;
}

uint32_t AudioAlerts::snoozeRemainingSec() const {
    if (!isSnoozed()) return 0;
    return (_snoozeUntilMs - millis()) / 1000UL;
}

void AudioAlerts::playToneBlocking(float freqHz, uint16_t durationMs, uint8_t volumePct) {
#if HAS_I2S_AUDIO
    const uint32_t totalSamples = (SAMPLE_RATE * durationMs) / 1000;
    const uint32_t fadeSamples  = std::min<uint32_t>(totalSamples / 6, 240);
    const float maxAmp = 14000.0f * (volumePct / 100.0f);
    const float phaseStep = (2.0f * M_PI * freqHz) / static_cast<float>(SAMPLE_RATE);

    int16_t chunk[256]; // 128 stereo frames
    float phase = 0.0f;
    uint32_t pos = 0;

    while (pos < totalSamples) {
        size_t frames = std::min<uint32_t>(128, totalSamples - pos);
        for (size_t i = 0; i < frames; i++) {
            uint32_t idx = pos + i;
            float env = 1.0f;
            if (idx < fadeSamples) {
                env = static_cast<float>(idx) / static_cast<float>(fadeSamples);
            } else if (idx > totalSamples - fadeSamples) {
                env = static_cast<float>(totalSamples - idx) / static_cast<float>(fadeSamples);
            }
            int16_t sample = static_cast<int16_t>(sinf(phase) * maxAmp * env);
            chunk[i * 2]     = sample;
            chunk[i * 2 + 1] = sample;
            phase += phaseStep;
            if (phase >= 2.0f * M_PI) phase -= 2.0f * M_PI;
        }
        size_t written = 0;
        i2s_write(I2S_NUM_0, chunk, frames * 2 * sizeof(int16_t), &written, pdMS_TO_TICKS(100));
        pos += frames;
    }
#else
    (void)freqHz;
    (void)durationMs;
    (void)volumePct;
#endif
}

void AudioAlerts::playSilenceBlocking(uint16_t durationMs) {
#if HAS_I2S_AUDIO
    i2s_zero_dma_buffer(I2S_NUM_0);
    vTaskDelay(pdMS_TO_TICKS(durationMs));
#else
    (void)durationMs;
#endif
}

void AudioAlerts::audioTask(void* param) {
    AudioAlerts* self = static_cast<AudioAlerts*>(param);
    SoundRequest req;

    for (;;) {
        if (xQueueReceive(soundQueue, &req, portMAX_DELAY) == pdTRUE) {
            switch (req.type) {
                case AlertSoundType::TEST_CHIME:
                    self->playToneBlocking(659.25f, 120, req.volumePct); // E5
                    self->playSilenceBlocking(40);
                    self->playToneBlocking(880.00f, 180, req.volumePct); // A5
                    break;

                case AlertSoundType::HIGH_BG:
                    // Gentle ascending double chime
                    self->playToneBlocking(587.33f, 160, req.volumePct); // D5
                    self->playSilenceBlocking(80);
                    self->playToneBlocking(783.99f, 220, req.volumePct); // G5
                    break;

                case AlertSoundType::URGENT_LOW:
                    // Distinct urgent triple pulse (SugarPixel-inspired)
                    for (int r = 0; r < 2; r++) {
                        self->playToneBlocking(880.0f, 140, req.volumePct);
                        self->playSilenceBlocking(70);
                        self->playToneBlocking(660.0f, 140, req.volumePct);
                        self->playSilenceBlocking(70);
                        self->playToneBlocking(880.0f, 220, req.volumePct);
                        if (r == 0) self->playSilenceBlocking(260);
                    }
                    break;

                default:
                    break;
            }
            self->playSilenceBlocking(40);
        }
    }
}
