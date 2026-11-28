#pragma once

#include <Arduino.h>
#include <lvgl.h>
#include "nightscout_client.h"

class UiManager {
public:
    void begin();
    void update(const SugarSnapshot& snap);

    void showDashboard();
    void showSettings();
    void showSetupPortal(const char* apSsid, const char* apIp, const char* subtitle = nullptr);

    // Callbacks triggered from UI buttons (consumed in main loop)
    bool consumeRefreshClicked();
    bool consumeStartPortalClicked();
    bool consumeTestSoundClicked();

private:
    enum class ActiveScreen : uint8_t { DASHBOARD, SETTINGS, SETUP };
    ActiveScreen _activeScreen = ActiveScreen::DASHBOARD;

    lv_obj_t* _scrDash     = nullptr;
    lv_obj_t* _scrSettings = nullptr;
    lv_obj_t* _scrSetup    = nullptr;

    // Dashboard widgets
    lv_obj_t* _lblClock      = nullptr;
    lv_obj_t* _lblAge        = nullptr;
    lv_obj_t* _agePill       = nullptr;
    lv_obj_t* _lblIobCob     = nullptr;
    lv_obj_t* _lblWifiIcon   = nullptr;
    lv_obj_t* _lblSoundIcon  = nullptr;

    lv_obj_t* _heroCard      = nullptr;
    lv_obj_t* _lblBgValue    = nullptr;
    lv_obj_t* _arrowCanvas   = nullptr;
    lv_obj_t* _lblDelta      = nullptr;
    lv_obj_t* _lblUnitTrend  = nullptr;
    lv_obj_t* _statusBadge   = nullptr;
    lv_obj_t* _lblStatusText = nullptr;
    lv_obj_t* _btnSnooze     = nullptr;
    lv_obj_t* _lblSnooze     = nullptr;

    lv_obj_t* _lblGraphRange = nullptr;
    lv_obj_t* _btnTf[4]      = {nullptr, nullptr, nullptr, nullptr};
    lv_obj_t* _graphCanvas   = nullptr;

    // Settings widgets
    lv_obj_t* _sliderBright  = nullptr;
    lv_obj_t* _lblBrightVal  = nullptr;
    lv_obj_t* _btnUnits      = nullptr;
    lv_obj_t* _lblUnitsBtn   = nullptr;
    lv_obj_t* _swSound       = nullptr;
    lv_obj_t* _lblNetInfo    = nullptr;

    // Setup portal widgets
    lv_obj_t* _lblSetupSsid  = nullptr;
    lv_obj_t* _lblSetupIp    = nullptr;
    lv_obj_t* _lblSetupSub   = nullptr;

    // Off-screen PSRAM canvas buffers
    lv_color_t* _arrowBuf    = nullptr;
    lv_color_t* _graphBuf    = nullptr;

    uint32_t _lastDataVersion   = 0xFFFFFFFF;
    uint32_t _lastUiRefreshMs   = 0;
    uint8_t  _lastGraphHours    = 0;
    bool     _lastUseMmol       = true;
    bool     _pulseState        = false;

    bool _refreshClicked     = false;
    bool _startPortalClicked = false;
    bool _testSoundClicked   = false;

    void buildDashboardScreen();
    void buildSettingsScreen();
    void buildSetupScreen();

    void refreshSettingsWidgets();
    void updateTimeframeButtons(uint8_t activeHours);
    void drawTrendArrow(TrendDirection dir, lv_color_t color);
    void drawSugarGraph(const SugarSnapshot& snap);

    lv_color_t bgColorForSgv(uint16_t sgv, bool stale) const;
    static String formatBg(float mgdl, bool useMmol);
    static String formatDelta(float deltaMgdl, bool useMmol);

    // Canvas RGB565 fast drawing primitives
    static void cFillRect(uint16_t* buf, int w, int h, int x, int y, int rw, int rh, uint16_t col);
    static void cBlendRect(uint16_t* buf, int w, int h, int x, int y, int rw, int rh, uint16_t col, uint8_t alpha);
    static void cDrawHLineDashed(uint16_t* buf, int w, int h, int x1, int x2, int y, uint16_t col, int dash, int gap);
    static void cDrawVLine(uint16_t* buf, int w, int h, int x, int y1, int y2, uint16_t col);
    static void cDrawLine(uint16_t* buf, int w, int h, int x0, int y0, int x1, int y1, uint16_t col);
    static void cDrawThickLine(uint16_t* buf, int w, int h, float x0, float y0, float x1, float y1, float thickness, uint16_t col);
    static void cFillCircle(uint16_t* buf, int w, int h, int cx, int cy, int r, uint16_t col);
    static void cDrawCircleRing(uint16_t* buf, int w, int h, int cx, int cy, int r, uint16_t col);
};

extern UiManager uiMgr;
