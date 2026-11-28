#pragma once

#include <Arduino.h>

enum class AlertSoundType : uint8_t {
    NONE = 0,
    TEST_CHIME,
    HIGH_BG,
    URGENT_LOW
};

class AudioAlerts {
public:
    void begin();
    void play(AlertSoundType type, uint8_t volumePct);
    void snooze(uint32_t durationMs = 15UL * 60UL * 1000UL);
    void clearSnooze();
    bool isSnoozed() const;
    uint32_t snoozeRemainingSec() const;

private:
    bool     _initialized = false;
    uint32_t _snoozeUntilMs = 0;

    static void audioTask(void* param);
    void playToneBlocking(float freqHz, uint16_t durationMs, uint8_t volumePct);
    void playSilenceBlocking(uint16_t durationMs);
};

extern AudioAlerts audioAlerts;
