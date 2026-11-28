#include "display_driver.h"
#include "board_config.h"

#include <Wire.h>
#include <Arduino_GFX_Library.h>
#include <time.h>

DisplayDriver displayDriver;

static Arduino_DataBus* gfxBus   = nullptr;
static Arduino_GFX*     gfxPanel = nullptr;
static Arduino_Canvas*  gfxCanvas = nullptr;

// LVGL draw buffers in PSRAM
static lv_disp_draw_buf_t dispDrawBuf;
static lv_color_t* lvBuf1 = nullptr;
static lv_color_t* lvBuf2 = nullptr;
static lv_disp_drv_t dispDrv;
static lv_indev_drv_t indevDrv;

static const uint8_t BL_PWM_CH = 0;

static void lvglFlushTrampoline(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* color_p) {
    displayDriver.flushDisplay(drv, area, color_p);
}

static void lvglTouchTrampoline(lv_indev_drv_t* drv, lv_indev_data_t* data) {
    displayDriver.readTouch(drv, data);
}

void DisplayDriver::writeBacklightPwm(uint8_t pct) {
    pct = constrain(pct, 0, 100);
    _currentBrightness = pct;
    // Slight perceptual gamma curve so low night brightness looks smooth
    uint8_t duty = static_cast<uint8_t>(roundf(powf(pct / 100.0f, 1.6f) * 255.0f));
    if (pct > 0 && duty < 4) duty = 4;
#if !LCD_BL_ACTIVE_HIGH
    duty = 255 - duty;
#endif
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
    ledcWrite(LCD_BL_PIN, duty);
#else
    ledcWrite(BL_PWM_CH, duty);
#endif
}

void DisplayDriver::setBrightness(uint8_t pct) {
    writeBacklightPwm(constrain(pct, 5, 100));
}

void DisplayDriver::setFlipped(bool flipped) {
    if (_flipped != flipped) {
        _flipped = flipped;
        // Force full screen redraw in new orientation
        lv_obj_invalidate(lv_scr_act());
    }
}

bool DisplayDriver::begin(bool flipped, uint8_t brightnessPct) {
    _flipped = flipped;
    _lastTouchMs = millis();

    // Configure PWM backlight (off during init to prevent flash)
#if defined(ESP_ARDUINO_VERSION_MAJOR) && (ESP_ARDUINO_VERSION_MAJOR >= 3)
    ledcAttach(LCD_BL_PIN, 5000, 8);
#else
    ledcSetup(BL_PWM_CH, 5000, 8);
    ledcAttachPin(LCD_BL_PIN, BL_PWM_CH);
#endif
    writeBacklightPwm(0);

    // Initialize Display Hardware
#if defined(BOARD_JC3248W535)
    gfxBus = new Arduino_ESP32QSPI(
        LCD_CS_PIN, LCD_SCK_PIN, LCD_D0_PIN, LCD_D1_PIN, LCD_D2_PIN, LCD_D3_PIN
    );
    gfxPanel = new Arduino_AXS15231B(
        gfxBus, LCD_RST_PIN, 0, false, PANEL_NATIVE_W, PANEL_NATIVE_H
    );
    // Portrait framebuffer in PSRAM; software-rotated in flushDisplay for tear-free landscape
    gfxCanvas = new Arduino_Canvas(PANEL_NATIVE_W, PANEL_NATIVE_H, gfxPanel, 0, 0, 0);
    if (!gfxCanvas->begin()) {
        Serial.println("[DISP] ERROR: Arduino_Canvas begin() failed (check PSRAM!)");
        return false;
    }
    gfxCanvas->fillScreen(0x0000);
    gfxCanvas->flush();
#elif defined(BOARD_ST7796_SPI)
    gfxBus = new Arduino_ESP32SPI(LCD_DC_PIN, LCD_CS_PIN, LCD_SCK_PIN, LCD_MOSI_PIN, LCD_MISO_PIN);
    gfxPanel = new Arduino_ST7796(gfxBus, LCD_RST_PIN, 0, true, PANEL_NATIVE_W, PANEL_NATIVE_H);
    gfxCanvas = new Arduino_Canvas(PANEL_NATIVE_W, PANEL_NATIVE_H, gfxPanel, 0, 0, 0);
    if (!gfxCanvas->begin()) {
        Serial.println("[DISP] ERROR: Arduino_Canvas begin() failed");
        return false;
    }
    gfxCanvas->fillScreen(0x0000);
    gfxCanvas->flush();
#endif

    // Initialize Capacitive Touch I2C
    Wire.begin(TOUCH_SDA_PIN, TOUCH_SCL_PIN, TOUCH_I2C_FREQ);
    Wire.setTimeOut(20);
#if TOUCH_INT_PIN >= 0
    pinMode(TOUCH_INT_PIN, INPUT_PULLUP);
#endif

    // Initialize LVGL
    lv_init();

    // Allocate two 1/4-screen buffers in PSRAM for fast double-buffered rendering
    const size_t bufPixels = UI_WIDTH * (UI_HEIGHT / 4);
    lvBuf1 = static_cast<lv_color_t*>(heap_caps_malloc(bufPixels * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    lvBuf2 = static_cast<lv_color_t*>(heap_caps_malloc(bufPixels * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!lvBuf1) {
        Serial.println("[DISP] PSRAM alloc fallback to internal RAM");
        lvBuf1 = static_cast<lv_color_t*>(malloc((UI_WIDTH * 40) * sizeof(lv_color_t)));
        lv_disp_draw_buf_init(&dispDrawBuf, lvBuf1, nullptr, UI_WIDTH * 40);
    } else {
        lv_disp_draw_buf_init(&dispDrawBuf, lvBuf1, lvBuf2, bufPixels);
    }

    lv_disp_drv_init(&dispDrv);
    dispDrv.hor_res = UI_WIDTH;
    dispDrv.ver_res = UI_HEIGHT;
    dispDrv.flush_cb = lvglFlushTrampoline;
    dispDrv.draw_buf = &dispDrawBuf;
    lv_disp_drv_register(&dispDrv);

    lv_indev_drv_init(&indevDrv);
    indevDrv.type = LV_INDEV_TYPE_POINTER;
    indevDrv.read_cb = lvglTouchTrampoline;
    lv_indev_drv_register(&indevDrv);

    // Turn on backlight smoothly
    setBrightness(brightnessPct);
    Serial.printf("[DISP] Ready: %s (%dx%d landscape, PSRAM free: %u KB)\n",
                  BOARD_NAME, UI_WIDTH, UI_HEIGHT,
                  static_cast<unsigned>(ESP.getFreePsram() / 1024));
    return true;
}

void DisplayDriver::flushDisplay(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* color_p) {
    if (!gfxCanvas) {
        lv_disp_flush_ready(drv);
        return;
    }

    uint16_t* fb = gfxCanvas->getFramebuffer();
    if (!fb) {
        lv_disp_flush_ready(drv);
        return;
    }

    const uint16_t* src = reinterpret_cast<const uint16_t*>(color_p);
    const int32_t x1 = area->x1;
    const int32_t y1 = area->y1;
    const int32_t x2 = area->x2;
    const int32_t y2 = area->y2;

    if (!_flipped) {
        // Landscape 90 deg CCW: px = (319 - ly), py = lx
        for (int32_t ly = y1; ly <= y2; ly++) {
            const int32_t px = (PANEL_NATIVE_W - 1) - ly;
            uint16_t* dstCol = fb + (x1 * PANEL_NATIVE_W) + px;
            for (int32_t lx = x1; lx <= x2; lx++) {
                *dstCol = *src++;
                dstCol += PANEL_NATIVE_W;
            }
        }
    } else {
        // Landscape 90 deg CW (180 deg flipped): px = ly, py = (479 - lx)
        for (int32_t ly = y1; ly <= y2; ly++) {
            const int32_t px = ly;
            uint16_t* dstCol = fb + ((PANEL_NATIVE_H - 1 - x1) * PANEL_NATIVE_W) + px;
            for (int32_t lx = x1; lx <= x2; lx++) {
                *dstCol = *src++;
                dstCol -= PANEL_NATIVE_W;
            }
        }
    }

    // Flush the full QSPI frame once all dirty strips of this LVGL refresh pass are copied
    if (lv_disp_flush_is_last(drv)) {
        gfxCanvas->flush();
    }

    lv_disp_flush_ready(drv);
}

bool DisplayDriver::readRawTouch(uint16_t& rawX, uint16_t& rawY) {
#if defined(BOARD_JC3248W535)
    // AXS15231B I2C touch read command (11 bytes -> 8 byte response)
    static const uint8_t readCmd[11] = {
        0xB5, 0xAB, 0xA5, 0x5A, 0x00, 0x00, 0x00, 0x08, 0x00, 0x00, 0x00
    };
    uint8_t buf[8] = {0};

    Wire.beginTransmission(TOUCH_I2C_ADDR);
    Wire.write(readCmd, sizeof(readCmd));
    if (Wire.endTransmission() != 0) {
        return false;
    }

    uint8_t got = Wire.requestFrom(static_cast<uint8_t>(TOUCH_I2C_ADDR), static_cast<uint8_t>(8));
    if (got < 8) {
        return false;
    }
    for (int i = 0; i < 8; i++) {
        buf[i] = Wire.read();
    }

    uint8_t gesture   = buf[0];
    uint8_t numPoints = buf[1];
    uint8_t event     = buf[2] >> 6; // 0 = down, 1 = up, 2 = contact

    if (gesture == 0 && numPoints > 0 && numPoints <= 5 && event != 1) {
        uint16_t x = ((buf[2] & 0x0F) << 8) | buf[3];
        uint16_t y = ((buf[4] & 0x0F) << 8) | buf[5];
        if (x < PANEL_NATIVE_W && y < PANEL_NATIVE_H) {
            rawX = x;
            rawY = y;
            return true;
        }
    }
    return false;

#elif defined(BOARD_ST7796_SPI)
    // FT6336U I2C capacitive touch read
    Wire.beginTransmission(TOUCH_I2C_ADDR);
    Wire.write(0x02);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom(static_cast<uint8_t>(TOUCH_I2C_ADDR), static_cast<uint8_t>(5)) < 5) return false;

    uint8_t touches = Wire.read() & 0x0F;
    uint8_t xh = Wire.read();
    uint8_t xl = Wire.read();
    uint8_t yh = Wire.read();
    uint8_t yl = Wire.read();
    if (touches > 0 && touches <= 2) {
        rawX = ((xh & 0x0F) << 8) | xl;
        rawY = ((yh & 0x0F) << 8) | yl;
        return true;
    }
    return false;
#else
    return false;
#endif
}

void DisplayDriver::readTouch(lv_indev_drv_t* drv, lv_indev_data_t* data) {
    (void)drv;
    uint16_t rawX = 0, rawY = 0;
    if (readRawTouch(rawX, rawY)) {
        int32_t lx, ly;
        if (!_flipped) {
            // Inverse of px = 319 - ly, py = lx
            lx = rawY;
            ly = (PANEL_NATIVE_W - 1) - rawX;
        } else {
            // Inverse of px = ly, py = 479 - lx
            lx = (PANEL_NATIVE_H - 1) - rawY;
            ly = rawX;
        }
        data->point.x = constrain(lx, 0, UI_WIDTH - 1);
        data->point.y = constrain(ly, 0, UI_HEIGHT - 1);
        data->state   = LV_INDEV_STATE_PR;
        _lastTouchMs  = millis();
    } else {
        data->state = LV_INDEV_STATE_REL;
    }
}

void DisplayDriver::updateAutoBrightness(bool nightDimEnabled, uint8_t startHr, uint8_t endHr,
                                         uint8_t dayPct, uint8_t nightPct) {
    uint8_t target = dayPct;

    // Stay bright for 30 seconds after any touch so user can read/configure easily at night
    bool recentlyTouched = (millis() - _lastTouchMs) < 30000UL;

    if (nightDimEnabled && !recentlyTouched) {
        struct tm timeinfo;
        if (getLocalTime(&timeinfo, 0)) {
            int hr = timeinfo.tm_hour;
            bool inNight = false;
            if (startHr > endHr) {
                inNight = (hr >= startHr || hr < endHr);
            } else if (startHr < endHr) {
                inNight = (hr >= startHr && hr < endHr);
            }
            if (inNight) {
                target = nightPct;
            }
        }
    }

    if (target != _currentBrightness) {
        setBrightness(target);
    }
}
