#pragma once

#include <Arduino.h>

enum class UnitMode : uint8_t {
    AUTO = 0,   // Auto-detect from Nightscout /api/v1/status.json
    MMOL = 1,   // mmol/L
    MGDL = 2    // mg/dL
};

enum class AuthMode : uint8_t {
    NONE       = 0,  // Public Nightscout (no token/secret)
    TOKEN      = 1,  // Readable access token (?token=...)
    API_SECRET = 2   // API_SECRET (sent as SHA-1 'api-secret' header)
};

struct AppConfig {
    // Wi-Fi
    String wifiSsid;
    String wifiPass;

    // Nightscout
    String nightscoutUrl;
    AuthMode authMode;
    String nightscoutAuth;   // Token or API_SECRET
    uint16_t pollIntervalSec;

    // Units & Thresholds (stored internally in mg/dL like Nightscout)
    UnitMode unitMode;
    bool detectedMmol;       // Updated from Nightscout status.json
    uint16_t bgUrgentLow;    // Default 55 mg/dL (3.1 mmol/L)
    uint16_t bgTargetLow;    // Default 70 mg/dL (3.9 mmol/L)
    uint16_t bgTargetHigh;   // Default 180 mg/dL (10.0 mmol/L)
    uint16_t bgUrgentHigh;   // Default 250 mg/dL (13.9 mmol/L)

    // Display
    uint8_t brightness;      // 10..100 %
    bool nightDimEnabled;
    uint8_t nightDimStartHr; // Default 22
    uint8_t nightDimEndHr;   // Default 7
    uint8_t nightBrightness; // Default 15 %
    bool screenFlipped;      // Rotate 180° (landscape left vs right)
    uint8_t graphHours;      // 3, 6, 12, or 24

    // Audio Alerts
    bool soundEnabled;
    uint8_t soundVolume;     // 10..100 %
    bool quietHoursEnabled;

    // Timezone
    String tzPosix;

    bool useMmol() const {
        if (unitMode == UnitMode::MMOL) return true;
        if (unitMode == UnitMode::MGDL) return false;
        return detectedMmol;
    }

    bool hasWifi() const {
        return wifiSsid.length() > 0;
    }
};

class ConfigManager {
public:
    void begin();
    void load();
    void save();
    void factoryReset();

    AppConfig& get() { return _cfg; }
    const AppConfig& get() const { return _cfg; }

private:
    AppConfig _cfg;
    void setDefaults();
};

extern ConfigManager configMgr;
