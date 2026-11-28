#include <Arduino.h>
#include <WiFi.h>
#include <time.h>

#include "board_config.h"
#include "config_manager.h"
#include "display_driver.h"
#include "audio_alerts.h"
#include "nightscout_client.h"
#include "web_portal.h"
#include "ui_manager.h"

static bool     ntpConfigured      = false;
static bool     wifiConnecting     = false;
static uint32_t wifiConnectStartMs = 0;
static uint32_t lastAutoBrightMs   = 0;
static uint32_t lastAlertSoundMs   = 0;
static int64_t  lastAlertedEpoch   = 0;

static bool isInNightHours() {
    const AppConfig& cfg = configMgr.get();
    struct tm timeinfo;
    if (!getLocalTime(&timeinfo, 0)) return false;
    int hr = timeinfo.tm_hour;
    if (cfg.nightDimStartHr > cfg.nightDimEndHr) {
        return (hr >= cfg.nightDimStartHr || hr < cfg.nightDimEndHr);
    }
    if (cfg.nightDimStartHr < cfg.nightDimEndHr) {
        return (hr >= cfg.nightDimStartHr && hr < cfg.nightDimEndHr);
    }
    return false;
}

static void startWifiConnection() {
    const AppConfig& cfg = configMgr.get();
    if (!cfg.hasWifi()) return;

    Serial.printf("[WIFI] Connecting to '%s'...\n", cfg.wifiSsid.c_str());
    WiFi.mode(webPortal.isApActive() ? WIFI_AP_STA : WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
    wifiConnecting = true;
    wifiConnectStartMs = millis();
}

static void syncTimezone() {
    const AppConfig& cfg = configMgr.get();
    configTzTime(cfg.tzPosix.c_str(), "pool.ntp.org", "time.cloudflare.com", "time.google.com");
    ntpConfigured = true;
    Serial.printf("[NTP] Configured TZ: %s\n", cfg.tzPosix.c_str());
}

// ============================================================================
// Core 0 Background Task: HTTPS Nightscout Polling
// Keeps TLS handshakes completely off Core 1 so touch & LVGL stay fluid
// ============================================================================
static void networkTask(void* param) {
    (void)param;
    uint32_t lastPollMs = 0;
    bool firstFetchDone = false;

    for (;;) {
        if (WiFi.status() == WL_CONNECTED) {
            const uint32_t intervalMs = static_cast<uint32_t>(configMgr.get().pollIntervalSec) * 1000UL;
            const uint32_t now = millis();
            bool requested = nightscout.isFetchRequested();

            if (!firstFetchDone || requested || (now - lastPollMs >= intervalMs)) {
                lastPollMs = now;
                nightscout.fetchAll();
                firstFetchDone = true;
            }
        } else {
            firstFetchDone = false;
        }
        vTaskDelay(pdMS_TO_TICKS(250));
    }
}

static void evaluateGlucoseAlerts(const SugarSnapshot& snap) {
    if (!snap.hasData) return;

    const AppConfig& cfg = configMgr.get();
    if (!cfg.soundEnabled || audioAlerts.isSnoozed()) return;
    if (cfg.quietHoursEnabled && isInNightHours()) return;

    // Ignore stale readings (> 10 min old) for sound alarms
    time_t sysNow = time(nullptr);
    if (sysNow > 1600000000LL && (static_cast<int64_t>(sysNow) - snap.latestEpochSec) >= 600) {
        return;
    }

    const uint32_t nowMs = millis();
    const bool newReading = (snap.latestEpochSec != lastAlertedEpoch);
    const bool cooldownElapsed = (nowMs - lastAlertSoundMs) >= (5UL * 60UL * 1000UL);

    if (snap.latestSgv <= cfg.bgUrgentLow) {
        if (newReading || cooldownElapsed) {
            audioAlerts.play(AlertSoundType::URGENT_LOW, cfg.soundVolume);
            lastAlertSoundMs = nowMs;
            lastAlertedEpoch = snap.latestEpochSec;
        }
    } else if (snap.latestSgv >= cfg.bgUrgentHigh) {
        if (newReading && cooldownElapsed) {
            audioAlerts.play(AlertSoundType::HIGH_BG, cfg.soundVolume);
            lastAlertSoundMs = nowMs;
            lastAlertedEpoch = snap.latestEpochSec;
        }
    } else {
        // Returned to normal range: clear snooze so future alerts fire immediately
        if (audioAlerts.isSnoozed()) {
            audioAlerts.clearSnooze();
        }
    }
}

void setup() {
    Serial.begin(115200);
    delay(200);
    Serial.println("\n=== SugarDisplay Boot ===");
    Serial.printf("Board: %s\n", BOARD_NAME);
    Serial.printf("Flash: %u MB | PSRAM: %u KB\n",
                  static_cast<unsigned>(ESP.getFlashChipSize() / (1024 * 1024)),
                  static_cast<unsigned>(ESP.getPsramSize() / 1024));

    configMgr.begin();
    const AppConfig& cfg = configMgr.get();

    if (!displayDriver.begin(cfg.screenFlipped, cfg.brightness)) {
        Serial.println("[MAIN] FATAL: Display initialization failed!");
    }

    audioAlerts.begin();
    nightscout.begin();
    uiMgr.begin();

    if (cfg.hasWifi()) {
        startWifiConnection();
        uiMgr.showDashboard();
    } else {
        webPortal.beginCaptivePortal();
        uiMgr.showSetupPortal(
            webPortal.getApSsid().c_str(),
            webPortal.getApIp().c_str(),
            "First-time setup: connect to Wi-Fi below to enter your Wi-Fi & Nightscout settings."
        );
    }

    // Start Nightscout HTTPS polling worker on Core 0
    xTaskCreatePinnedToCore(networkTask, "netTask", 10240, nullptr, 1, nullptr, 0);
}

void loop() {
    // 1. Run LVGL UI & capacitive touch
    lv_timer_handler();

    // 2. Service HTTP Web Config / Captive Portal
    webPortal.handleClient();

    // 3. Handle Wi-Fi state transitions
    if (wifiConnecting) {
        if (WiFi.status() == WL_CONNECTED) {
            wifiConnecting = false;
            Serial.printf("[WIFI] Connected! IP: %s\n", WiFi.localIP().toString().c_str());
            if (webPortal.isApActive()) {
                webPortal.stopCaptivePortal();
                WiFi.mode(WIFI_STA);
            }
            webPortal.beginStationServer();
            syncTimezone();
            nightscout.requestImmediateFetch();
            uiMgr.showDashboard();
        } else if (millis() - wifiConnectStartMs > 20000UL) {
            wifiConnecting = false;
            Serial.println("[WIFI] Connection timeout -> opening setup portal");
            if (!webPortal.isApActive()) {
                webPortal.beginCaptivePortal();
                uiMgr.showSetupPortal(
                    webPortal.getApSsid().c_str(),
                    webPortal.getApIp().c_str(),
                    "Could not join saved Wi-Fi. Connect below to update Wi-Fi credentials."
                );
            }
        }
    }

    // 4. Handle changes saved from Web Config Portal
    if (webPortal.consumeConfigChanged()) {
        const AppConfig& cfg = configMgr.get();
        displayDriver.setFlipped(cfg.screenFlipped);
        displayDriver.setBrightness(cfg.brightness);
        syncTimezone();
        nightscout.requestImmediateFetch();
    }
    if (webPortal.consumeWifiChanged()) {
        startWifiConnection();
    }

    // 5. Handle Touchscreen Action Buttons
    if (uiMgr.consumeRefreshClicked()) {
        nightscout.requestImmediateFetch();
    }
    if (uiMgr.consumeTestSoundClicked()) {
        audioAlerts.play(AlertSoundType::TEST_CHIME, configMgr.get().soundVolume);
    }
    if (uiMgr.consumeStartPortalClicked()) {
        webPortal.beginCaptivePortal();
        uiMgr.showSetupPortal(
            webPortal.getApSsid().c_str(),
            webPortal.getApIp().c_str(),
            "Setup AP active. Connect from your phone or PC to configure all settings."
        );
    }

    // 6. Update SugarPixel Dashboard & Alerts
    static SugarSnapshot snap;
    nightscout.getSnapshot(snap);
    uiMgr.update(snap);
    evaluateGlucoseAlerts(snap);

    // 7. Automatic Night-Dimming Backlight Control
    if (millis() - lastAutoBrightMs >= 5000UL) {
        lastAutoBrightMs = millis();
        const AppConfig& cfg = configMgr.get();
        displayDriver.updateAutoBrightness(
            cfg.nightDimEnabled,
            cfg.nightDimStartHr,
            cfg.nightDimEndHr,
            cfg.brightness,
            cfg.nightBrightness
        );
    }

    delay(5);
}
