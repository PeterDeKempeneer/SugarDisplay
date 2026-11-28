#pragma once

#include <Arduino.h>
#include <lvgl.h>

class DisplayDriver {
public:
    bool begin(bool flipped, uint8_t brightnessPct);

    // Brightness (5..100%)
    void setBrightness(uint8_t pct);
    uint8_t getBrightness() const { return _currentBrightness; }

    // 180-degree landscape flip (live switchable)
    void setFlipped(bool flipped);
    bool isFlipped() const { return _flipped; }

    // Night-dimming & touch wake helpers
    void updateAutoBrightness(bool nightDimEnabled, uint8_t startHr, uint8_t endHr,
                              uint8_t dayPct, uint8_t nightPct);
    uint32_t getLastTouchMillis() const { return _lastTouchMs; }
    void notifyActivity() { _lastTouchMs = millis(); }

    // Called internally by LVGL callbacks
    void flushDisplay(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* color_p);
    void readTouch(lv_indev_drv_t* drv, lv_indev_data_t* data);

private:
    bool     _flipped = false;
    uint8_t  _currentBrightness = 85;
    uint32_t _lastTouchMs = 0;

    bool readRawTouch(uint16_t& rawX, uint16_t& rawY);
    void writeBacklightPwm(uint8_t pct);
};

extern DisplayDriver displayDriver;
