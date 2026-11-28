#include "ui_manager.h"
#include "board_config.h"
#include "config_manager.h"
#include "display_driver.h"
#include "audio_alerts.h"

#include <WiFi.h>
#include <algorithm>
#include <math.h>
#include <time.h>

LV_FONT_DECLARE(font_sugar_88);

UiManager uiMgr;

// Canvas sizes
static constexpr int ARROW_W = 68;
static constexpr int ARROW_H = 68;
static constexpr int GRAPH_W = 446;
static constexpr int GRAPH_H = 116;

// Dark SugarPixel Color Palette
static inline lv_color_t colBg()         { return lv_color_hex(0x0A0D14); }
static inline lv_color_t colCard()       { return lv_color_hex(0x141926); }
static inline lv_color_t colBorder()     { return lv_color_hex(0x232B3E); }
static inline lv_color_t colText()       { return lv_color_hex(0xF5F7FA); }
static inline lv_color_t colMuted()      { return lv_color_hex(0x8E9BB5); }
static inline lv_color_t colUrgentLow()  { return lv_color_hex(0xFF3B30); }
static inline lv_color_t colLow()        { return lv_color_hex(0xFF7A30); }
static inline lv_color_t colInRange()    { return lv_color_hex(0x30D158); }
static inline lv_color_t colHigh()       { return lv_color_hex(0xFFD60A); }
static inline lv_color_t colUrgentHigh() { return lv_color_hex(0xFF4588); }
static inline lv_color_t colStale()      { return lv_color_hex(0x6E7891); }
static inline lv_color_t colAccent()     { return lv_color_hex(0x2563EB); }

static const uint8_t TF_HOURS[4] = {3, 6, 12, 24};

void UiManager::begin() {
    // Allocate PSRAM canvas buffers
    _arrowBuf = static_cast<lv_color_t*>(heap_caps_malloc(ARROW_W * ARROW_H * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!_arrowBuf) _arrowBuf = static_cast<lv_color_t*>(malloc(ARROW_W * ARROW_H * sizeof(lv_color_t)));

    _graphBuf = static_cast<lv_color_t*>(heap_caps_malloc(GRAPH_W * GRAPH_H * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!_graphBuf) _graphBuf = static_cast<lv_color_t*>(malloc(GRAPH_W * GRAPH_H * sizeof(lv_color_t)));

    buildDashboardScreen();
    buildSettingsScreen();
    buildSetupScreen();

    showDashboard();
}

bool UiManager::consumeRefreshClicked() {
    if (_refreshClicked) { _refreshClicked = false; return true; }
    return false;
}

bool UiManager::consumeStartPortalClicked() {
    if (_startPortalClicked) { _startPortalClicked = false; return true; }
    return false;
}

bool UiManager::consumeTestSoundClicked() {
    if (_testSoundClicked) { _testSoundClicked = false; return true; }
    return false;
}

void UiManager::showDashboard() {
    _activeScreen = ActiveScreen::DASHBOARD;
    _lastDataVersion = 0xFFFFFFFF; // Force full redraw
    lv_scr_load(_scrDash);
}

void UiManager::showSettings() {
    _activeScreen = ActiveScreen::SETTINGS;
    refreshSettingsWidgets();
    lv_scr_load(_scrSettings);
}

void UiManager::showSetupPortal(const char* apSsid, const char* apIp, const char* subtitle) {
    _activeScreen = ActiveScreen::SETUP;
    if (_lblSetupSsid) lv_label_set_text_fmt(_lblSetupSsid, "Wi-Fi: %s", apSsid);
    if (_lblSetupIp)   lv_label_set_text_fmt(_lblSetupIp, "Open: http://%s", apIp);
    if (_lblSetupSub) {
        lv_label_set_text(_lblSetupSub, subtitle ? subtitle : "Connect from your phone or PC to configure Wi-Fi & Nightscout.");
    }
    lv_scr_load(_scrSetup);
}

// ============================================================================
// Dashboard Screen (480x320 Landscape SugarPixel Layout)
// ============================================================================
void UiManager::buildDashboardScreen() {
    _scrDash = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(_scrDash, colBg(), 0);
    lv_obj_set_style_bg_opa(_scrDash, LV_OPA_COVER, 0);
    lv_obj_clear_flag(_scrDash, LV_OBJ_FLAG_SCROLLABLE);

    // --- TOP STATUS BAR (y: 0..38) ---
    _lblClock = lv_label_create(_scrDash);
    lv_obj_set_style_text_font(_lblClock, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(_lblClock, colText(), 0);
    lv_label_set_text(_lblClock, "--:--");
    lv_obj_set_pos(_lblClock, 12, 8);

    // Data age pill
    _agePill = lv_obj_create(_scrDash);
    lv_obj_set_size(_agePill, 108, 24);
    lv_obj_set_pos(_agePill, 82, 7);
    lv_obj_set_style_bg_color(_agePill, colCard(), 0);
    lv_obj_set_style_border_color(_agePill, colBorder(), 0);
    lv_obj_set_style_border_width(_agePill, 1, 0);
    lv_obj_set_style_radius(_agePill, 12, 0);
    lv_obj_set_style_pad_all(_agePill, 0, 0);
    lv_obj_clear_flag(_agePill, LV_OBJ_FLAG_SCROLLABLE);

    _lblAge = lv_label_create(_agePill);
    lv_obj_set_style_text_font(_lblAge, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(_lblAge, colMuted(), 0);
    lv_label_set_text(_lblAge, "Connecting...");
    lv_obj_center(_lblAge);

    // Optional IOB / COB readout
    _lblIobCob = lv_label_create(_scrDash);
    lv_obj_set_style_text_font(_lblIobCob, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblIobCob, lv_color_hex(0x60A5FA), 0);
    lv_label_set_text(_lblIobCob, "");
    lv_obj_set_pos(_lblIobCob, 198, 11);

    // Sound & Wi-Fi small status icons
    _lblSoundIcon = lv_label_create(_scrDash);
    lv_obj_set_style_text_font(_lblSoundIcon, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblSoundIcon, colMuted(), 0);
    lv_label_set_text(_lblSoundIcon, LV_SYMBOL_VOLUME_MAX);
    lv_obj_set_pos(_lblSoundIcon, 344, 11);

    _lblWifiIcon = lv_label_create(_scrDash);
    lv_obj_set_style_text_font(_lblWifiIcon, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblWifiIcon, colInRange(), 0);
    lv_label_set_text(_lblWifiIcon, LV_SYMBOL_WIFI);
    lv_obj_set_pos(_lblWifiIcon, 368, 11);

    // Manual Refresh button
    lv_obj_t* btnRef = lv_btn_create(_scrDash);
    lv_obj_set_size(btnRef, 36, 28);
    lv_obj_set_pos(btnRef, 394, 5);
    lv_obj_set_style_bg_color(btnRef, colCard(), 0);
    lv_obj_set_style_border_color(btnRef, colBorder(), 0);
    lv_obj_set_style_border_width(btnRef, 1, 0);
    lv_obj_set_style_radius(btnRef, 8, 0);
    lv_obj_set_style_shadow_width(btnRef, 0, 0);
    lv_obj_t* lRef = lv_label_create(btnRef);
    lv_label_set_text(lRef, LV_SYMBOL_REFRESH);
    lv_obj_set_style_text_color(lRef, colText(), 0);
    lv_obj_center(lRef);
    lv_obj_add_event_cb(btnRef, [](lv_event_t* e) {
        (void)e;
        uiMgr._refreshClicked = true;
    }, LV_EVENT_CLICKED, nullptr);

    // Settings gear button
    lv_obj_t* btnCfg = lv_btn_create(_scrDash);
    lv_obj_set_size(btnCfg, 36, 28);
    lv_obj_set_pos(btnCfg, 434, 5);
    lv_obj_set_style_bg_color(btnCfg, colCard(), 0);
    lv_obj_set_style_border_color(btnCfg, colBorder(), 0);
    lv_obj_set_style_border_width(btnCfg, 1, 0);
    lv_obj_set_style_radius(btnCfg, 8, 0);
    lv_obj_set_style_shadow_width(btnCfg, 0, 0);
    lv_obj_t* lCfg = lv_label_create(btnCfg);
    lv_label_set_text(lCfg, LV_SYMBOL_SETTINGS);
    lv_obj_set_style_text_color(lCfg, colText(), 0);
    lv_obj_center(lCfg);
    lv_obj_add_event_cb(btnCfg, [](lv_event_t* e) {
        (void)e;
        uiMgr.showSettings();
    }, LV_EVENT_CLICKED, nullptr);

    // --- HERO GLUCOSE CARD (y: 40..154, h: 114) ---
    _heroCard = lv_obj_create(_scrDash);
    lv_obj_set_size(_heroCard, 460, 114);
    lv_obj_set_pos(_heroCard, 10, 40);
    lv_obj_set_style_bg_color(_heroCard, colCard(), 0);
    lv_obj_set_style_border_color(_heroCard, colBorder(), 0);
    lv_obj_set_style_border_width(_heroCard, 2, 0);
    lv_obj_set_style_radius(_heroCard, 14, 0);
    lv_obj_set_style_pad_all(_heroCard, 0, 0);
    lv_obj_clear_flag(_heroCard, LV_OBJ_FLAG_SCROLLABLE);

    // Giant 88px Glucose Number
    _lblBgValue = lv_label_create(_heroCard);
    lv_obj_set_style_text_font(_lblBgValue, &font_sugar_88, 0);
    lv_obj_set_style_text_color(_lblBgValue, colMuted(), 0);
    lv_label_set_text(_lblBgValue, "---");
    lv_obj_set_pos(_lblBgValue, 16, 18);

    // Crisp Vector Trend Arrow Canvas
    _arrowCanvas = lv_canvas_create(_heroCard);
    lv_canvas_set_buffer(_arrowCanvas, _arrowBuf, ARROW_W, ARROW_H, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(_arrowCanvas, 212, 22);
    drawTrendArrow(TrendDirection::NONE, colMuted());

    // Right column: Delta, Units+Trend, Status/Snooze Pill
    _lblDelta = lv_label_create(_heroCard);
    lv_obj_set_style_text_font(_lblDelta, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(_lblDelta, colText(), 0);
    lv_label_set_text(_lblDelta, "--");
    lv_obj_set_pos(_lblDelta, 294, 14);

    _lblUnitTrend = lv_label_create(_heroCard);
    lv_obj_set_style_text_font(_lblUnitTrend, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblUnitTrend, colMuted(), 0);
    lv_label_set_text(_lblUnitTrend, "Nightscout");
    lv_obj_set_pos(_lblUnitTrend, 294, 48);

    // Status badge (shown normally)
    _statusBadge = lv_obj_create(_heroCard);
    lv_obj_set_size(_statusBadge, 148, 30);
    lv_obj_set_pos(_statusBadge, 294, 72);
    lv_obj_set_style_bg_color(_statusBadge, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_border_width(_statusBadge, 0, 0);
    lv_obj_set_style_radius(_statusBadge, 8, 0);
    lv_obj_set_style_pad_all(_statusBadge, 0, 0);
    lv_obj_clear_flag(_statusBadge, LV_OBJ_FLAG_SCROLLABLE);

    _lblStatusText = lv_label_create(_statusBadge);
    lv_obj_set_style_text_font(_lblStatusText, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblStatusText, colText(), 0);
    lv_label_set_text(_lblStatusText, "WAITING");
    lv_obj_center(_lblStatusText);

    // Snooze button (overlays status badge during active alert)
    _btnSnooze = lv_btn_create(_heroCard);
    lv_obj_set_size(_btnSnooze, 148, 30);
    lv_obj_set_pos(_btnSnooze, 294, 72);
    lv_obj_set_style_bg_color(_btnSnooze, colUrgentLow(), 0);
    lv_obj_set_style_radius(_btnSnooze, 8, 0);
    lv_obj_set_style_shadow_width(_btnSnooze, 0, 0);
    _lblSnooze = lv_label_create(_btnSnooze);
    lv_obj_set_style_text_font(_lblSnooze, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblSnooze, colText(), 0);
    lv_label_set_text(_lblSnooze, LV_SYMBOL_MUTE " SNOOZE 15m");
    lv_obj_center(_lblSnooze);
    lv_obj_add_flag(_btnSnooze, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_event_cb(_btnSnooze, [](lv_event_t* e) {
        (void)e;
        audioAlerts.snooze(15UL * 60UL * 1000UL);
        uiMgr._lastDataVersion = 0xFFFFFFFF;
    }, LV_EVENT_CLICKED, nullptr);

    // --- CGM GRAPH CARD (y: 160..312, h: 152) ---
    lv_obj_t* graphCard = lv_obj_create(_scrDash);
    lv_obj_set_size(graphCard, 460, 152);
    lv_obj_set_pos(graphCard, 10, 160);
    lv_obj_set_style_bg_color(graphCard, colCard(), 0);
    lv_obj_set_style_border_color(graphCard, colBorder(), 0);
    lv_obj_set_style_border_width(graphCard, 1, 0);
    lv_obj_set_style_radius(graphCard, 14, 0);
    lv_obj_set_style_pad_all(graphCard, 0, 0);
    lv_obj_clear_flag(graphCard, LV_OBJ_FLAG_SCROLLABLE);

    _lblGraphRange = lv_label_create(graphCard);
    lv_obj_set_style_text_font(_lblGraphRange, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(_lblGraphRange, colMuted(), 0);
    lv_label_set_text(_lblGraphRange, "GLUCOSE HISTORY");
    lv_obj_set_pos(_lblGraphRange, 12, 8);

    // Timeframe selector pills: 3H, 6H, 12H, 24H
    static const char* tfLabels[4] = {"3H", "6H", "12H", "24H"};
    for (int i = 0; i < 4; i++) {
        _btnTf[i] = lv_btn_create(graphCard);
        lv_obj_set_size(_btnTf[i], 42, 22);
        lv_obj_set_pos(_btnTf[i], 278 + (i * 44), 4);
        lv_obj_set_style_radius(_btnTf[i], 6, 0);
        lv_obj_set_style_shadow_width(_btnTf[i], 0, 0);
        lv_obj_set_style_pad_all(_btnTf[i], 0, 0);

        lv_obj_t* l = lv_label_create(_btnTf[i]);
        lv_obj_set_style_text_font(l, &lv_font_montserrat_12, 0);
        lv_label_set_text(l, tfLabels[i]);
        lv_obj_center(l);

        lv_obj_add_event_cb(_btnTf[i], [](lv_event_t* e) {
            uint8_t hrs = static_cast<uint8_t>(reinterpret_cast<uintptr_t>(lv_event_get_user_data(e)));
            configMgr.get().graphHours = hrs;
            configMgr.save();
            uiMgr.updateTimeframeButtons(hrs);
            uiMgr._lastDataVersion = 0xFFFFFFFF;
        }, LV_EVENT_CLICKED, reinterpret_cast<void*>(static_cast<uintptr_t>(TF_HOURS[i])));
    }
    updateTimeframeButtons(configMgr.get().graphHours);

    // High-res Graph Canvas
    _graphCanvas = lv_canvas_create(graphCard);
    lv_canvas_set_buffer(_graphCanvas, _graphBuf, GRAPH_W, GRAPH_H, LV_IMG_CF_TRUE_COLOR);
    lv_obj_set_pos(_graphCanvas, 6, 30);
    cFillRect(reinterpret_cast<uint16_t*>(_graphBuf), GRAPH_W, GRAPH_H, 0, 0, GRAPH_W, GRAPH_H, colCard().full);
    lv_obj_invalidate(_graphCanvas);
}

// ============================================================================
// Settings Screen (480x320)
// ============================================================================
void UiManager::buildSettingsScreen() {
    _scrSettings = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(_scrSettings, colBg(), 0);
    lv_obj_set_style_bg_opa(_scrSettings, LV_OPA_COVER, 0);
    lv_obj_clear_flag(_scrSettings, LV_OBJ_FLAG_SCROLLABLE);

    // Header bar
    lv_obj_t* btnBack = lv_btn_create(_scrSettings);
    lv_obj_set_size(btnBack, 86, 32);
    lv_obj_set_pos(btnBack, 12, 10);
    lv_obj_set_style_bg_color(btnBack, colCard(), 0);
    lv_obj_set_style_border_color(btnBack, colBorder(), 0);
    lv_obj_set_style_border_width(btnBack, 1, 0);
    lv_obj_set_style_radius(btnBack, 8, 0);
    lv_obj_set_style_shadow_width(btnBack, 0, 0);
    lv_obj_t* lBack = lv_label_create(btnBack);
    lv_label_set_text(lBack, LV_SYMBOL_LEFT " Back");
    lv_obj_set_style_text_color(lBack, colText(), 0);
    lv_obj_center(lBack);
    lv_obj_add_event_cb(btnBack, [](lv_event_t* e) {
        (void)e;
        configMgr.save();
        uiMgr.showDashboard();
    }, LV_EVENT_CLICKED, nullptr);

    lv_obj_t* title = lv_label_create(_scrSettings);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(title, colText(), 0);
    lv_label_set_text(title, "SugarDisplay Settings");
    lv_obj_set_pos(title, 114, 15);

    // --- Left Card: Display & Controls ---
    lv_obj_t* leftCard = lv_obj_create(_scrSettings);
    lv_obj_set_size(leftCard, 224, 256);
    lv_obj_set_pos(leftCard, 12, 52);
    lv_obj_set_style_bg_color(leftCard, colCard(), 0);
    lv_obj_set_style_border_color(leftCard, colBorder(), 0);
    lv_obj_set_style_border_width(leftCard, 1, 0);
    lv_obj_set_style_radius(leftCard, 12, 0);
    lv_obj_set_style_pad_all(leftCard, 12, 0);
    lv_obj_clear_flag(leftCard, LV_OBJ_FLAG_SCROLLABLE);

    _lblBrightVal = lv_label_create(leftCard);
    lv_obj_set_style_text_font(_lblBrightVal, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblBrightVal, colText(), 0);
    lv_label_set_text(_lblBrightVal, "Brightness: 85%");
    lv_obj_set_pos(_lblBrightVal, 0, 0);

    _sliderBright = lv_slider_create(leftCard);
    lv_slider_set_range(_sliderBright, 10, 100);
    lv_obj_set_size(_sliderBright, 194, 14);
    lv_obj_set_pos(_sliderBright, 2, 26);
    lv_obj_set_style_bg_color(_sliderBright, colAccent(), LV_PART_INDICATOR);
    lv_obj_set_style_bg_color(_sliderBright, colText(), LV_PART_KNOB);
    lv_obj_add_event_cb(_sliderBright, [](lv_event_t* e) {
        int val = lv_slider_get_value(lv_event_get_target(e));
        configMgr.get().brightness = static_cast<uint8_t>(val);
        displayDriver.setBrightness(static_cast<uint8_t>(val));
        lv_label_set_text_fmt(uiMgr._lblBrightVal, "Brightness: %d%%", val);
    }, LV_EVENT_VALUE_CHANGED, nullptr);

    // Units cycle button
    lv_obj_t* lUnit = lv_label_create(leftCard);
    lv_obj_set_style_text_font(lUnit, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(lUnit, colMuted(), 0);
    lv_label_set_text(lUnit, "Glucose Units");
    lv_obj_set_pos(lUnit, 0, 56);

    _btnUnits = lv_btn_create(leftCard);
    lv_obj_set_size(_btnUnits, 198, 34);
    lv_obj_set_pos(_btnUnits, 0, 78);
    lv_obj_set_style_bg_color(_btnUnits, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(_btnUnits, 8, 0);
    lv_obj_set_style_shadow_width(_btnUnits, 0, 0);
    _lblUnitsBtn = lv_label_create(_btnUnits);
    lv_obj_set_style_text_font(_lblUnitsBtn, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblUnitsBtn, colText(), 0);
    lv_obj_center(_lblUnitsBtn);
    lv_obj_add_event_cb(_btnUnits, [](lv_event_t* e) {
        (void)e;
        AppConfig& cfg = configMgr.get();
        uint8_t next = (static_cast<uint8_t>(cfg.unitMode) + 1) % 3;
        cfg.unitMode = static_cast<UnitMode>(next);
        configMgr.save();
        uiMgr.refreshSettingsWidgets();
    }, LV_EVENT_CLICKED, nullptr);

    // Sound switch + Test Chime
    lv_obj_t* lSnd = lv_label_create(leftCard);
    lv_obj_set_style_text_font(lSnd, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(lSnd, colText(), 0);
    lv_label_set_text(lSnd, "Alert Sounds");
    lv_obj_set_pos(lSnd, 0, 128);

    _swSound = lv_switch_create(leftCard);
    lv_obj_set_size(_swSound, 52, 26);
    lv_obj_set_pos(_swSound, 144, 124);
    lv_obj_add_event_cb(_swSound, [](lv_event_t* e) {
        bool on = lv_obj_has_state(lv_event_get_target(e), LV_STATE_CHECKED);
        configMgr.get().soundEnabled = on;
        configMgr.save();
    }, LV_EVENT_VALUE_CHANGED, nullptr);

    lv_obj_t* btnTest = lv_btn_create(leftCard);
    lv_obj_set_size(btnTest, 94, 34);
    lv_obj_set_pos(btnTest, 0, 166);
    lv_obj_set_style_bg_color(btnTest, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(btnTest, 8, 0);
    lv_obj_set_style_shadow_width(btnTest, 0, 0);
    lv_obj_t* lTest = lv_label_create(btnTest);
    lv_label_set_text(lTest, LV_SYMBOL_BELL " Test");
    lv_obj_set_style_text_font(lTest, &lv_font_montserrat_14, 0);
    lv_obj_center(lTest);
    lv_obj_add_event_cb(btnTest, [](lv_event_t* e) {
        (void)e;
        uiMgr._testSoundClicked = true;
    }, LV_EVENT_CLICKED, nullptr);

    // Flip 180 button
    lv_obj_t* btnFlip = lv_btn_create(leftCard);
    lv_obj_set_size(btnFlip, 96, 34);
    lv_obj_set_pos(btnFlip, 102, 166);
    lv_obj_set_style_bg_color(btnFlip, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(btnFlip, 8, 0);
    lv_obj_set_style_shadow_width(btnFlip, 0, 0);
    lv_obj_t* lFlip = lv_label_create(btnFlip);
    lv_label_set_text(lFlip, "Flip 180");
    lv_obj_set_style_text_font(lFlip, &lv_font_montserrat_14, 0);
    lv_obj_center(lFlip);
    lv_obj_add_event_cb(btnFlip, [](lv_event_t* e) {
        (void)e;
        AppConfig& cfg = configMgr.get();
        cfg.screenFlipped = !cfg.screenFlipped;
        configMgr.save();
        displayDriver.setFlipped(cfg.screenFlipped);
    }, LV_EVENT_CLICKED, nullptr);

    // --- Right Card: Network & Web Config ---
    lv_obj_t* rightCard = lv_obj_create(_scrSettings);
    lv_obj_set_size(rightCard, 224, 256);
    lv_obj_set_pos(rightCard, 244, 52);
    lv_obj_set_style_bg_color(rightCard, colCard(), 0);
    lv_obj_set_style_border_color(rightCard, colBorder(), 0);
    lv_obj_set_style_border_width(rightCard, 1, 0);
    lv_obj_set_style_radius(rightCard, 12, 0);
    lv_obj_set_style_pad_all(rightCard, 12, 0);
    lv_obj_clear_flag(rightCard, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* rTitle = lv_label_create(rightCard);
    lv_obj_set_style_text_font(rTitle, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(rTitle, lv_color_hex(0x93C5FD), 0);
    lv_label_set_text(rTitle, "Network & Nightscout");
    lv_obj_set_pos(rTitle, 0, 0);

    _lblNetInfo = lv_label_create(rightCard);
    lv_obj_set_style_text_font(_lblNetInfo, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(_lblNetInfo, colText(), 0);
    lv_obj_set_width(_lblNetInfo, 198);
    lv_label_set_long_mode(_lblNetInfo, LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(_lblNetInfo, 0, 24);
    lv_label_set_text(_lblNetInfo, "");

    lv_obj_t* btnPortal = lv_btn_create(rightCard);
    lv_obj_set_size(btnPortal, 198, 38);
    lv_obj_set_pos(btnPortal, 0, 188);
    lv_obj_set_style_bg_color(btnPortal, colAccent(), 0);
    lv_obj_set_style_radius(btnPortal, 8, 0);
    lv_obj_set_style_shadow_width(btnPortal, 0, 0);
    lv_obj_t* lPortal = lv_label_create(btnPortal);
    lv_label_set_text(lPortal, LV_SYMBOL_WIFI " Wi-Fi Setup Portal");
    lv_obj_set_style_text_font(lPortal, &lv_font_montserrat_14, 0);
    lv_obj_center(lPortal);
    lv_obj_add_event_cb(btnPortal, [](lv_event_t* e) {
        (void)e;
        uiMgr._startPortalClicked = true;
    }, LV_EVENT_CLICKED, nullptr);
}

void UiManager::refreshSettingsWidgets() {
    const AppConfig& cfg = configMgr.get();
    lv_slider_set_value(_sliderBright, cfg.brightness, LV_ANIM_OFF);
    lv_label_set_text_fmt(_lblBrightVal, "Brightness: %u%%", cfg.brightness);

    const char* uText = "Auto (Nightscout)";
    if (cfg.unitMode == UnitMode::MMOL) uText = "mmol/L";
    else if (cfg.unitMode == UnitMode::MGDL) uText = "mg/dL";
    else uText = cfg.detectedMmol ? "Auto (mmol/L)" : "Auto (mg/dL)";
    lv_label_set_text(_lblUnitsBtn, uText);

    if (cfg.soundEnabled) lv_obj_add_state(_swSound, LV_STATE_CHECKED);
    else                  lv_obj_clear_state(_swSound, LV_STATE_CHECKED);

    String info;
    if (WiFi.status() == WL_CONNECTED) {
        info = "Wi-Fi: " + WiFi.SSID() + "\n";
        info += "IP: " + WiFi.localIP().toString() + "\n";
        info += "Web UI: http://sugardisplay.local\n";
        info += "Signal: " + String(WiFi.RSSI()) + " dBm\n\n";
    } else {
        info = "Wi-Fi: Disconnected\n\n";
    }
    info += "Source:\n" + cfg.nightscoutUrl + "\n\n";
    info += "Edit thresholds, token & TZ via Web UI.";
    lv_label_set_text(_lblNetInfo, info.c_str());
}

// ============================================================================
// Captive Portal Setup Screen (480x320)
// ============================================================================
void UiManager::buildSetupScreen() {
    _scrSetup = lv_obj_create(nullptr);
    lv_obj_set_style_bg_color(_scrSetup, colBg(), 0);
    lv_obj_set_style_bg_opa(_scrSetup, LV_OPA_COVER, 0);
    lv_obj_clear_flag(_scrSetup, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* card = lv_obj_create(_scrSetup);
    lv_obj_set_size(card, 436, 276);
    lv_obj_center(card);
    lv_obj_set_style_bg_color(card, colCard(), 0);
    lv_obj_set_style_border_color(card, colAccent(), 0);
    lv_obj_set_style_border_width(card, 2, 0);
    lv_obj_set_style_radius(card, 16, 0);
    lv_obj_set_style_pad_all(card, 20, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* title = lv_label_create(card);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_28, 0);
    lv_obj_set_style_text_color(title, colInRange(), 0);
    lv_label_set_text(title, "SugarDisplay Setup");
    lv_obj_align(title, LV_ALIGN_TOP_MID, 0, 0);

    _lblSetupSub = lv_label_create(card);
    lv_obj_set_style_text_font(_lblSetupSub, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(_lblSetupSub, colMuted(), 0);
    lv_obj_set_width(_lblSetupSub, 390);
    lv_obj_set_style_text_align(_lblSetupSub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(_lblSetupSub, "Connect your phone or PC to configure Wi-Fi & Nightscout.");
    lv_obj_align(_lblSetupSub, LV_ALIGN_TOP_MID, 0, 42);

    _lblSetupSsid = lv_label_create(card);
    lv_obj_set_style_text_font(_lblSetupSsid, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(_lblSetupSsid, colText(), 0);
    lv_label_set_text(_lblSetupSsid, "Wi-Fi: SugarDisplay-Setup");
    lv_obj_align(_lblSetupSsid, LV_ALIGN_TOP_MID, 0, 96);

    _lblSetupIp = lv_label_create(card);
    lv_obj_set_style_text_font(_lblSetupIp, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(_lblSetupIp, lv_color_hex(0x60A5FA), 0);
    lv_label_set_text(_lblSetupIp, "Open: http://192.168.4.1");
    lv_obj_align(_lblSetupIp, LV_ALIGN_TOP_MID, 0, 134);

    lv_obj_t* nsHint = lv_label_create(card);
    lv_obj_set_style_text_font(nsHint, &lv_font_montserrat_12, 0);
    lv_obj_set_style_text_color(nsHint, colMuted(), 0);
    lv_label_set_text(nsHint, "Configure Wi-Fi, Nightscout URL, token & timezone in the portal");
    lv_obj_align(nsHint, LV_ALIGN_BOTTOM_MID, 0, -28);

    lv_obj_t* btnClose = lv_btn_create(card);
    lv_obj_set_size(btnClose, 160, 30);
    lv_obj_align(btnClose, LV_ALIGN_BOTTOM_MID, 0, 4);
    lv_obj_set_style_bg_color(btnClose, lv_color_hex(0x1E293B), 0);
    lv_obj_set_style_radius(btnClose, 8, 0);
    lv_obj_set_style_shadow_width(btnClose, 0, 0);
    lv_obj_t* lClose = lv_label_create(btnClose);
    lv_label_set_text(lClose, "Back to Monitor");
    lv_obj_set_style_text_font(lClose, &lv_font_montserrat_12, 0);
    lv_obj_center(lClose);
    lv_obj_add_event_cb(btnClose, [](lv_event_t* e) {
        (void)e;
        uiMgr.showDashboard();
    }, LV_EVENT_CLICKED, nullptr);
}

void UiManager::updateTimeframeButtons(uint8_t activeHours) {
    for (int i = 0; i < 4; i++) {
        if (!_btnTf[i]) continue;
        bool active = (TF_HOURS[i] == activeHours);
        lv_obj_set_style_bg_color(_btnTf[i], active ? colAccent() : lv_color_hex(0x1E293B), 0);
        lv_obj_t* child = lv_obj_get_child(_btnTf[i], 0);
        if (child) {
            lv_obj_set_style_text_color(child, active ? colText() : colMuted(), 0);
        }
    }
}

// ============================================================================
// Periodic UI Update (called from Core 1 main loop)
// ============================================================================
void UiManager::update(const SugarSnapshot& snap) {
    if (_activeScreen != ActiveScreen::DASHBOARD) return;

    const uint32_t nowMs = millis();
    const AppConfig& cfg = configMgr.get();
    const bool useMmol   = cfg.useMmol();

    // Update clock & age pill every 1 second
    bool tick1s = (nowMs - _lastUiRefreshMs >= 1000UL);
    bool dataChanged = (snap.version != _lastDataVersion) ||
                       (_lastGraphHours != cfg.graphHours) ||
                       (_lastUseMmol != useMmol);

    if (!tick1s && !dataChanged) return;
    _lastUiRefreshMs = nowMs;
    _pulseState = !_pulseState;

    // 1. Update Clock
    struct tm timeinfo;
    if (getLocalTime(&timeinfo, 0)) {
        char tbuf[8];
        snprintf(tbuf, sizeof(tbuf), "%02d:%02d", timeinfo.tm_hour, timeinfo.tm_min);
        lv_label_set_text(_lblClock, tbuf);
    }

    // 2. Wi-Fi & Sound status icons
    bool wifiOk = (WiFi.status() == WL_CONNECTED);
    lv_obj_set_style_text_color(_lblWifiIcon, wifiOk ? colInRange() : colUrgentLow(), 0);
    if (!cfg.soundEnabled || audioAlerts.isSnoozed()) {
        lv_label_set_text(_lblSoundIcon, LV_SYMBOL_MUTE);
        lv_obj_set_style_text_color(_lblSoundIcon, colHigh(), 0);
    } else {
        lv_label_set_text(_lblSoundIcon, LV_SYMBOL_VOLUME_MAX);
        lv_obj_set_style_text_color(_lblSoundIcon, colMuted(), 0);
    }

    // 3. Age calculation & stale detection
    int64_t ageSec = -1;
    if (snap.hasData) {
        time_t sysNow = time(nullptr);
        if (sysNow > 1600000000LL) {
            ageSec = static_cast<int64_t>(sysNow) - snap.latestEpochSec;
        } else if (snap.lastSuccessMillis > 0) {
            ageSec = static_cast<int64_t>((nowMs - snap.lastSuccessMillis) / 1000UL);
        }
        if (ageSec < 0) ageSec = 0;
    }
    bool isStale = (snap.hasData && ageSec >= 600); // >= 10 min

    // Update age pill
    if (snap.fetching && !snap.hasData) {
        lv_label_set_text(_lblAge, "Syncing...");
        lv_obj_set_style_text_color(_lblAge, lv_color_hex(0x60A5FA), 0);
        lv_obj_set_style_border_color(_agePill, colBorder(), 0);
    } else if (!snap.hasData) {
        lv_label_set_text(_lblAge, wifiOk ? "No data" : "Offline");
        lv_obj_set_style_text_color(_lblAge, colUrgentLow(), 0);
        lv_obj_set_style_border_color(_agePill, colUrgentLow(), 0);
    } else {
        int ageMin = static_cast<int>(ageSec / 60);
        if (ageMin == 0) {
            lv_label_set_text(_lblAge, "Just now");
        } else if (ageMin < 60) {
            lv_label_set_text_fmt(_lblAge, "%s%d min ago", isStale ? "STALE " : "", ageMin);
        } else {
            lv_label_set_text_fmt(_lblAge, "STALE %dh+", ageMin / 60);
        }
        lv_color_t ageCol = isStale ? colUrgentLow() : (ageMin >= 6 ? colHigh() : colInRange());
        lv_obj_set_style_text_color(_lblAge, ageCol, 0);
        lv_obj_set_style_border_color(_agePill, isStale ? colUrgentLow() : colBorder(), 0);
    }

    // 4. Urgent alert border pulse & snooze button
    bool isUrgentLow  = snap.hasData && !isStale && (snap.latestSgv <= cfg.bgUrgentLow);
    bool isUrgentHigh = snap.hasData && !isStale && (snap.latestSgv >= cfg.bgUrgentHigh);
    bool isAlertActive = isUrgentLow || isUrgentHigh;

    if (isUrgentLow) {
        lv_obj_set_style_border_color(_heroCard, _pulseState ? colUrgentLow() : colCard(), 0);
    } else if (isUrgentHigh) {
        lv_obj_set_style_border_color(_heroCard, _pulseState ? colUrgentHigh() : colBorder(), 0);
    } else {
        lv_obj_set_style_border_color(_heroCard, colBorder(), 0);
    }

    if (isAlertActive && !audioAlerts.isSnoozed()) {
        lv_obj_clear_flag(_btnSnooze, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(_statusBadge, LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_bg_color(_btnSnooze, isUrgentLow ? colUrgentLow() : colUrgentHigh(), 0);
    } else {
        lv_obj_add_flag(_btnSnooze, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(_statusBadge, LV_OBJ_FLAG_HIDDEN);
        if (isAlertActive && audioAlerts.isSnoozed()) {
            uint32_t remMin = (audioAlerts.snoozeRemainingSec() + 59) / 60;
            lv_label_set_text_fmt(_lblSnooze, "SNOOZED");
            lv_label_set_text_fmt(_lblStatusText, "SNOOZED %lum", static_cast<unsigned long>(remMin));
            lv_obj_set_style_bg_color(_statusBadge, lv_color_hex(0x334155), 0);
            lv_obj_set_style_text_color(_lblStatusText, colHigh(), 0);
        }
    }

    // 5. Full data redraw when Nightscout snapshot or settings changed
    if (!dataChanged) return;
    _lastDataVersion = snap.version;
    _lastGraphHours  = cfg.graphHours;
    _lastUseMmol     = useMmol;

    // Optional IOB / COB pill
    if (snap.hasIob || snap.hasCob) {
        char icBuf[36] = "";
        if (snap.hasIob && snap.hasCob) {
            snprintf(icBuf, sizeof(icBuf), "IOB %.1fu  COB %.0fg", snap.iob, snap.cob);
        } else if (snap.hasIob) {
            snprintf(icBuf, sizeof(icBuf), "IOB %.1fu", snap.iob);
        } else {
            snprintf(icBuf, sizeof(icBuf), "COB %.0fg", snap.cob);
        }
        lv_label_set_text(_lblIobCob, icBuf);
    } else {
        lv_label_set_text(_lblIobCob, "");
    }

    if (!snap.hasData) {
        lv_label_set_text(_lblBgValue, "---");
        lv_obj_set_style_text_color(_lblBgValue, colMuted(), 0);
        drawTrendArrow(TrendDirection::NONE, colMuted());
        lv_label_set_text(_lblDelta, "--");
        lv_label_set_text(_lblUnitTrend, useMmol ? "mmol/L" : "mg/dL");
        lv_label_set_text(_lblStatusText, strlen(snap.lastError) > 0 ? snap.lastError : "WAITING");
        lv_obj_set_style_bg_color(_statusBadge, lv_color_hex(0x1E293B), 0);
        lv_obj_set_style_text_color(_lblStatusText, colMuted(), 0);
        drawSugarGraph(snap);
        return;
    }

    // Hero BG number & color
    lv_color_t mainCol = bgColorForSgv(snap.latestSgv, isStale);
    String bgStr = formatBg(snap.latestSgv, useMmol);
    lv_label_set_text(_lblBgValue, bgStr.c_str());
    lv_obj_set_style_text_color(_lblBgValue, mainCol, 0);

    // Trend arrow
    drawTrendArrow(snap.trend, mainCol);

    // Delta readout
    if (snap.hasDelta) {
        String dStr = formatDelta(snap.deltaMgdl, useMmol);
        lv_label_set_text(_lblDelta, dStr.c_str());
        lv_obj_set_style_text_color(_lblDelta, isStale ? colMuted() : colText(), 0);
    } else {
        lv_label_set_text(_lblDelta, "--");
        lv_obj_set_style_text_color(_lblDelta, colMuted(), 0);
    }

    // Units + trend description
    const char* dirText = NightscoutClient::directionLabel(snap.trend);
    if (strlen(dirText) > 0) {
        lv_label_set_text_fmt(_lblUnitTrend, "%s | %s", useMmol ? "mmol/L" : "mg/dL", dirText);
    } else {
        lv_label_set_text(_lblUnitTrend, useMmol ? "mmol/L" : "mg/dL");
    }

    // Status pill (when not displaying active snooze)
    if (!isAlertActive) {
        const char* st = "IN RANGE";
        lv_color_t pillBg = lv_color_hex(0x133322);
        lv_color_t pillFg = colInRange();
        if (isStale) {
            st = "STALE DATA";
            pillBg = lv_color_hex(0x2D2330);
            pillFg = colMuted();
        } else if (snap.latestSgv < cfg.bgTargetLow) {
            st = "LOW";
            pillBg = lv_color_hex(0x3B1D14);
            pillFg = colLow();
        } else if (snap.latestSgv > cfg.bgTargetHigh) {
            st = "HIGH";
            pillBg = lv_color_hex(0x362D10);
            pillFg = colHigh();
        }
        lv_label_set_text(_lblStatusText, st);
        lv_obj_set_style_bg_color(_statusBadge, pillBg, 0);
        lv_obj_set_style_text_color(_lblStatusText, pillFg, 0);
    }

    // Redraw CGM Graph
    drawSugarGraph(snap);
}

// ============================================================================
// Color & Formatting Helpers
// ============================================================================
lv_color_t UiManager::bgColorForSgv(uint16_t sgv, bool stale) const {
    if (stale) return colStale();
    const AppConfig& cfg = configMgr.get();
    if (sgv <= cfg.bgUrgentLow)  return colUrgentLow();
    if (sgv <  cfg.bgTargetLow)  return colLow();
    if (sgv <= cfg.bgTargetHigh) return colInRange();
    if (sgv <  cfg.bgUrgentHigh) return colHigh();
    return colUrgentHigh();
}

String UiManager::formatBg(float mgdl, bool useMmol) {
    char buf[16];
    if (useMmol) {
        snprintf(buf, sizeof(buf), "%.1f", NightscoutClient::mgdlToMmol(mgdl));
    } else {
        snprintf(buf, sizeof(buf), "%.0f", roundf(mgdl));
    }
    return String(buf);
}

String UiManager::formatDelta(float deltaMgdl, bool useMmol) {
    char buf[16];
    if (useMmol) {
        float dm = NightscoutClient::mgdlToMmol(deltaMgdl);
        // Avoid "-0.0"
        if (fabsf(dm) < 0.05f) dm = 0.0f;
        snprintf(buf, sizeof(buf), "%+.1f", dm);
    } else {
        int d = static_cast<int>(roundf(deltaMgdl));
        snprintf(buf, sizeof(buf), "%+d", d);
    }
    return String(buf);
}

// ============================================================================
// Crisp Vector Trend Arrow Renderer (68x68 RGB565 Canvas)
// ============================================================================
void UiManager::drawTrendArrow(TrendDirection dir, lv_color_t color) {
    if (!_arrowBuf || !_arrowCanvas) return;
    uint16_t* buf = reinterpret_cast<uint16_t*>(_arrowBuf);
    uint16_t bg   = colCard().full;
    uint16_t fg   = color.full;
    cFillRect(buf, ARROW_W, ARROW_H, 0, 0, ARROW_W, ARROW_H, bg);

    if (dir == TrendDirection::NONE) {
        // Draw subtle horizontal dash
        cDrawThickLine(buf, ARROW_W, ARROW_H, 18, 34, 50, 34, 5.0f, colMuted().full);
        lv_obj_invalidate(_arrowCanvas);
        return;
    }

    auto drawOneArrow = [&](float cx, float cy, float angleRad, float len, float headLen, float thick) {
        float dx = cosf(angleRad);
        float dy = sinf(angleRad);
        float x0 = cx - dx * (len * 0.5f);
        float y0 = cy - dy * (len * 0.5f);
        float x1 = cx + dx * (len * 0.5f);
        float y1 = cy + dy * (len * 0.5f);

        cDrawThickLine(buf, ARROW_W, ARROW_H, x0, y0, x1, y1, thick, fg);

        // Two arrowhead wings at +/- 138 degrees
        float w1 = angleRad + 2.40f;
        float w2 = angleRad - 2.40f;
        cDrawThickLine(buf, ARROW_W, ARROW_H, x1, y1, x1 + cosf(w1) * headLen, y1 + sinf(w1) * headLen, thick, fg);
        cDrawThickLine(buf, ARROW_W, ARROW_H, x1, y1, x1 + cosf(w2) * headLen, y1 + sinf(w2) * headLen, thick, fg);
    };

    const float PI_F = 3.14159265f;
    switch (dir) {
        case TrendDirection::DOUBLE_UP:
            drawOneArrow(22, 34, -PI_F / 2.0f, 44, 15, 5.5f);
            drawOneArrow(46, 34, -PI_F / 2.0f, 44, 15, 5.5f);
            break;
        case TrendDirection::SINGLE_UP:
            drawOneArrow(34, 34, -PI_F / 2.0f, 46, 17, 6.5f);
            break;
        case TrendDirection::FORTY_FIVE_UP:
            drawOneArrow(34, 34, -PI_F / 4.0f, 46, 17, 6.5f);
            break;
        case TrendDirection::FLAT:
            drawOneArrow(34, 34, 0.0f, 46, 17, 6.5f);
            break;
        case TrendDirection::FORTY_FIVE_DOWN:
            drawOneArrow(34, 34, PI_F / 4.0f, 46, 17, 6.5f);
            break;
        case TrendDirection::SINGLE_DOWN:
            drawOneArrow(34, 34, PI_F / 2.0f, 46, 17, 6.5f);
            break;
        case TrendDirection::DOUBLE_DOWN:
            drawOneArrow(22, 34, PI_F / 2.0f, 44, 15, 5.5f);
            drawOneArrow(46, 34, PI_F / 2.0f, 44, 15, 5.5f);
            break;
        default:
            break;
    }

    lv_obj_invalidate(_arrowCanvas);
}

// ============================================================================
// High-Resolution CGM Graph Renderer (446x116 RGB565 Canvas)
// ============================================================================
void UiManager::drawSugarGraph(const SugarSnapshot& snap) {
    if (!_graphBuf || !_graphCanvas) return;
    uint16_t* buf = reinterpret_cast<uint16_t*>(_graphBuf);
    cFillRect(buf, GRAPH_W, GRAPH_H, 0, 0, GRAPH_W, GRAPH_H, colCard().full);

    const AppConfig& cfg = configMgr.get();
    const bool useMmol   = cfg.useMmol();
    const int hours      = cfg.graphHours;

    // Plot area inside canvas
    const int plotL = 40;
    const int plotR = GRAPH_W - 8;
    const int plotT = 6;
    const int plotB = GRAPH_H - 18;
    const int plotW = plotR - plotL;
    const int plotH = plotB - plotT;

    // Determine time window [tStart .. tEnd]
    int64_t tEnd = 0;
    time_t sysNow = time(nullptr);
    if (sysNow > 1600000000LL) {
        tEnd = static_cast<int64_t>(sysNow);
    } else if (snap.hasData) {
        tEnd = snap.latestEpochSec;
    }
    if (snap.hasData && snap.latestEpochSec > tEnd) {
        tEnd = snap.latestEpochSec;
    }
    const int64_t spanSec = static_cast<int64_t>(hours) * 3600LL;
    const int64_t tStart  = tEnd - spanSec;

    // Find min/max glucose inside the selected window for smart Y scaling
    uint16_t dataMin = 65535;
    uint16_t dataMax = 0;
    size_t visiblePts = 0;
    if (snap.hasData) {
        for (size_t i = 0; i < snap.count; i++) {
            if (snap.history[i].epochSec < tStart) continue;
            uint16_t v = snap.history[i].sgv;
            if (v < dataMin) dataMin = v;
            if (v > dataMax) dataMax = v;
            visiblePts++;
        }
    }

    if (visiblePts > 0) {
        String minS = formatBg(dataMin, useMmol);
        String maxS = formatBg(dataMax, useMmol);
        lv_label_set_text_fmt(_lblGraphRange, "%dH RANGE: %s - %s %s",
                              hours, minS.c_str(), maxS.c_str(), useMmol ? "mmol/L" : "mg/dL");
    } else {
        lv_label_set_text_fmt(_lblGraphRange, "%dH GLUCOSE HISTORY", hours);
    }

    // Y-axis bounds in mg/dL (always show at least 40..220 so target band stays readable)
    float yMin = 40.0f;
    float yMax = std::max<float>(220.0f, static_cast<float>(cfg.bgTargetHigh) + 30.0f);
    if (visiblePts > 0) {
        if (dataMin < 50) yMin = 30.0f;
        if (dataMax > yMax - 15.0f) yMax = static_cast<float>(dataMax) + 20.0f;
    }
    // Round yMax nicely
    if (useMmol) {
        float mmolMax = ceilf(NightscoutClient::mgdlToMmol(yMax) / 2.0f) * 2.0f;
        yMax = mmolMax * 18.0182f;
    } else {
        yMax = ceilf(yMax / 40.0f) * 40.0f;
    }

    auto valToY = [&](float mgdl) -> int {
        float norm = (mgdl - yMin) / (yMax - yMin);
        norm = constrain(norm, 0.0f, 1.0f);
        return plotB - static_cast<int>(roundf(norm * plotH));
    };

    auto timeToX = [&](int64_t ep) -> int {
        float norm = static_cast<float>(ep - tStart) / static_cast<float>(spanSec);
        norm = constrain(norm, 0.0f, 1.0f);
        return plotL + static_cast<int>(roundf(norm * plotW));
    };

    // 1. Subtle plot background
    cFillRect(buf, GRAPH_W, GRAPH_H, plotL, plotT, plotW, plotH, lv_color_hex(0x0E131E).full);

    // 2. Shaded target zone band (bgTargetLow..bgTargetHigh)
    int yTHigh = valToY(cfg.bgTargetHigh);
    int yTLow  = valToY(cfg.bgTargetLow);
    if (yTLow > yTHigh) {
        cBlendRect(buf, GRAPH_W, GRAPH_H, plotL, yTHigh, plotW, yTLow - yTHigh, colInRange().full, 28);
    }

    // 3. Vertical time gridlines + X-axis labels
    lv_draw_label_dsc_t lblDsc;
    lv_draw_label_dsc_init(&lblDsc);
    lblDsc.font  = &lv_font_montserrat_12;
    lblDsc.color = colMuted();
    lblDsc.align = LV_TEXT_ALIGN_CENTER;

    const int xTicks = (hours <= 3) ? 3 : 4;
    for (int i = 0; i <= xTicks; i++) {
        int gx = plotL + (plotW * i) / xTicks;
        if (i > 0 && i < xTicks) {
            cDrawVLine(buf, GRAPH_W, GRAPH_H, gx, plotT, plotB, lv_color_hex(0x1E2638).full);
        }
        char tLbl[12];
        if (i == xTicks) {
            strncpy(tLbl, "Now", sizeof(tLbl));
        } else if (sysNow > 1600000000LL) {
            time_t tickEp = static_cast<time_t>(tStart + (spanSec * i) / xTicks);
            struct tm tmTick;
            localtime_r(&tickEp, &tmTick);
            snprintf(tLbl, sizeof(tLbl), "%02d:%02d", tmTick.tm_hour, tmTick.tm_min);
        } else {
            int hrsAgo = hours - ((hours * i) / xTicks);
            snprintf(tLbl, sizeof(tLbl), "-%dh", hrsAgo);
        }
        int lx = constrain(gx - 22, plotL - 6, GRAPH_W - 44);
        lv_canvas_draw_text(_graphCanvas, lx, plotB + 3, 44, &lblDsc, tLbl);
    }

    // 4. Horizontal reference lines (Target High, Target Low, Urgent Low)
    cDrawHLineDashed(buf, GRAPH_W, GRAPH_H, plotL, plotR, yTHigh, lv_color_hex(0x6B5D1E).full, 4, 4);
    cDrawHLineDashed(buf, GRAPH_W, GRAPH_H, plotL, plotR, yTLow,  lv_color_hex(0x21633B).full, 4, 4);
    int yULow = valToY(cfg.bgUrgentLow);
    cDrawHLineDashed(buf, GRAPH_W, GRAPH_H, plotL, plotR, yULow,  lv_color_hex(0x7F1D1D).full, 3, 4);

    // 5. Y-axis tick labels (bottom, targetLow, targetHigh, top)
    lblDsc.align = LV_TEXT_ALIGN_RIGHT;
    float yTicks[4] = { yMin, static_cast<float>(cfg.bgTargetLow), static_cast<float>(cfg.bgTargetHigh), yMax };
    int lastDrawnY = 999;
    for (int i = 0; i < 4; i++) {
        int ty = valToY(yTicks[i]);
        if (abs(ty - lastDrawnY) < 16) continue; // Avoid overlapping labels
        lastDrawnY = ty;
        String ys = formatBg(yTicks[i], useMmol);
        int drawY = constrain(ty - 6, 0, plotB - 12);
        lv_canvas_draw_text(_graphCanvas, 0, drawY, plotL - 5, &lblDsc, ys.c_str());
    }

    // Plot border
    cDrawVLine(buf, GRAPH_W, GRAPH_H, plotL, plotT, plotB, colBorder().full);
    cDrawHLineDashed(buf, GRAPH_W, GRAPH_H, plotL, plotR, plotB, colBorder().full, plotW, 0);

    // 6. Plot CGM connecting lines & color-coded dots
    if (visiblePts > 0) {
        const int dotR = (hours <= 3) ? 3 : ((hours <= 12) ? 2 : 1);
        int prevX = -1, prevY = -1;
        int64_t prevEp = 0;
        int lastX = -1, lastY = -1;
        uint16_t lastCol = colInRange().full;

        for (size_t i = 0; i < snap.count; i++) {
            const SgvEntry& e = snap.history[i];
            if (e.epochSec < tStart) continue;

            int px = timeToX(e.epochSec);
            int py = valToY(e.sgv);
            uint16_t c = bgColorForSgv(e.sgv, false).full;

            // Connect consecutive readings unless there is a sensor gap (> 12 min)
            if (prevX >= 0 && (e.epochSec - prevEp) <= 720) {
                cDrawLine(buf, GRAPH_W, GRAPH_H, prevX, prevY, px, py, lv_color_hex(0x475569).full);
            }

            prevX = px;
            prevY = py;
            prevEp = e.epochSec;
            lastX = px;
            lastY = py;
            lastCol = c;
        }

        // Second pass for dots so dots always sit cleanly on top of connector lines
        for (size_t i = 0; i < snap.count; i++) {
            const SgvEntry& e = snap.history[i];
            if (e.epochSec < tStart) continue;
            int px = timeToX(e.epochSec);
            int py = valToY(e.sgv);
            uint16_t c = bgColorForSgv(e.sgv, false).full;
            cFillCircle(buf, GRAPH_W, GRAPH_H, px, py, dotR, c);
        }

        // Highlight newest reading with crisp outer ring
        if (lastX >= 0) {
            cFillCircle(buf, GRAPH_W, GRAPH_H, lastX, lastY, dotR + 1, lastCol);
            cDrawCircleRing(buf, GRAPH_W, GRAPH_H, lastX, lastY, dotR + 3, colText().full);
        }
    } else {
        lblDsc.align = LV_TEXT_ALIGN_CENTER;
        lv_canvas_draw_text(_graphCanvas, plotL, plotT + plotH / 2 - 8, plotW, &lblDsc, "Waiting for Nightscout readings...");
    }

    lv_obj_invalidate(_graphCanvas);
}

// ============================================================================
// Fast Direct RGB565 Canvas Primitives
// ============================================================================
void UiManager::cFillRect(uint16_t* buf, int w, int h, int x, int y, int rw, int rh, uint16_t col) {
    int x0 = std::max(0, x), y0 = std::max(0, y);
    int x1 = std::min(w, x + rw), y1 = std::min(h, y + rh);
    for (int py = y0; py < y1; py++) {
        uint16_t* row = buf + py * w;
        for (int px = x0; px < x1; px++) {
            row[px] = col;
        }
    }
}

void UiManager::cBlendRect(uint16_t* buf, int w, int h, int x, int y, int rw, int rh, uint16_t col, uint8_t alpha) {
    int x0 = std::max(0, x), y0 = std::max(0, y);
    int x1 = std::min(w, x + rw), y1 = std::min(h, y + rh);
    uint8_t sr = (col >> 11) & 0x1F;
    uint8_t sg = (col >> 5)  & 0x3F;
    uint8_t sb =  col        & 0x1F;
    uint16_t inv = 255 - alpha;

    for (int py = y0; py < y1; py++) {
        uint16_t* row = buf + py * w;
        for (int px = x0; px < x1; px++) {
            uint16_t d = row[px];
            uint8_t dr = ((sr * alpha) + (((d >> 11) & 0x1F) * inv)) >> 8;
            uint8_t dg = ((sg * alpha) + (((d >> 5)  & 0x3F) * inv)) >> 8;
            uint8_t db = ((sb * alpha) + (( d        & 0x1F) * inv)) >> 8;
            row[px] = (dr << 11) | (dg << 5) | db;
        }
    }
}

void UiManager::cDrawHLineDashed(uint16_t* buf, int w, int h, int x1, int x2, int y, uint16_t col, int dash, int gap) {
    if (y < 0 || y >= h) return;
    int a = std::max(0, x1), b = std::min(w - 1, x2);
    int period = std::max(1, dash + gap);
    uint16_t* row = buf + y * w;
    for (int x = a; x <= b; x++) {
        if (gap == 0 || ((x - a) % period) < dash) {
            row[x] = col;
        }
    }
}

void UiManager::cDrawVLine(uint16_t* buf, int w, int h, int x, int y1, int y2, uint16_t col) {
    if (x < 0 || x >= w) return;
    int a = std::max(0, y1), b = std::min(h - 1, y2);
    for (int y = a; y <= b; y++) {
        buf[y * w + x] = col;
    }
}

void UiManager::cDrawLine(uint16_t* buf, int w, int h, int x0, int y0, int x1, int y1, uint16_t col) {
    int dx = abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
    int dy = -abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
    int err = dx + dy;
    for (;;) {
        if (x0 >= 0 && x0 < w && y0 >= 0 && y0 < h) buf[y0 * w + x0] = col;
        if (x0 == x1 && y0 == y1) break;
        int e2 = 2 * err;
        if (e2 >= dy) { err += dy; x0 += sx; }
        if (e2 <= dx) { err += dx; y0 += sy; }
    }
}

void UiManager::cDrawThickLine(uint16_t* buf, int w, int h, float x0, float y0, float x1, float y1, float thickness, uint16_t col) {
    float r = thickness * 0.5f;
    int minX = std::max(0, static_cast<int>(floorf(std::min(x0, x1) - r - 1)));
    int maxX = std::min(w - 1, static_cast<int>(ceilf(std::max(x0, x1) + r + 1)));
    int minY = std::max(0, static_cast<int>(floorf(std::min(y0, y1) - r - 1)));
    int maxY = std::min(h - 1, static_cast<int>(ceilf(std::max(y0, y1) + r + 1)));

    float vx = x1 - x0;
    float vy = y1 - y0;
    float len2 = vx * vx + vy * vy;
    if (len2 < 0.0001f) len2 = 0.0001f;

    uint8_t sr = (col >> 11) & 0x1F;
    uint8_t sg = (col >> 5)  & 0x3F;
    uint8_t sb =  col        & 0x1F;

    for (int py = minY; py <= maxY; py++) {
        uint16_t* row = buf + py * w;
        for (int px = minX; px <= maxX; px++) {
            float t = ((px - x0) * vx + (py - y0) * vy) / len2;
            if (t < 0.0f) t = 0.0f;
            else if (t > 1.0f) t = 1.0f;
            float cx = x0 + t * vx;
            float cy = y0 + t * vy;
            float dist = sqrtf((px - cx) * (px - cx) + (py - cy) * (py - cy));
            if (dist <= r - 0.5f) {
                row[px] = col;
            } else if (dist < r + 0.5f) {
                // Smooth 1px anti-aliased edge
                float cov = (r + 0.5f) - dist;
                uint8_t alpha = static_cast<uint8_t>(constrain(cov * 255.0f, 0.0f, 255.0f));
                uint16_t inv = 255 - alpha;
                uint16_t d = row[px];
                uint8_t dr = ((sr * alpha) + (((d >> 11) & 0x1F) * inv)) >> 8;
                uint8_t dg = ((sg * alpha) + (((d >> 5)  & 0x3F) * inv)) >> 8;
                uint8_t db = ((sb * alpha) + (( d        & 0x1F) * inv)) >> 8;
                row[px] = (dr << 11) | (dg << 5) | db;
            }
        }
    }
}

void UiManager::cFillCircle(uint16_t* buf, int w, int h, int cx, int cy, int r, uint16_t col) {
    int r2 = r * r;
    for (int dy = -r; dy <= r; dy++) {
        int py = cy + dy;
        if (py < 0 || py >= h) continue;
        uint16_t* row = buf + py * w;
        for (int dx = -r; dx <= r; dx++) {
            int px = cx + dx;
            if (px < 0 || px >= w) continue;
            if (dx * dx + dy * dy <= r2) {
                row[px] = col;
            }
        }
    }
}

void UiManager::cDrawCircleRing(uint16_t* buf, int w, int h, int cx, int cy, int r, uint16_t col) {
    int rOut2 = r * r;
    int rIn2  = (r - 1) * (r - 1);
    for (int dy = -r; dy <= r; dy++) {
        int py = cy + dy;
        if (py < 0 || py >= h) continue;
        uint16_t* row = buf + py * w;
        for (int dx = -r; dx <= r; dx++) {
            int px = cx + dx;
            if (px < 0 || px >= w) continue;
            int d2 = dx * dx + dy * dy;
            if (d2 <= rOut2 && d2 >= rIn2) {
                row[px] = col;
            }
        }
    }
}
