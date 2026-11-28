#include "config_manager.h"
#include "board_config.h"
#include <Preferences.h>

ConfigManager configMgr;

static Preferences prefs;
static const char* PREF_NS = "sugardisp";

void ConfigManager::setDefaults() {
    _cfg.wifiSsid         = "";
    _cfg.wifiPass         = "";
    _cfg.nightscoutUrl    = DEFAULT_NIGHTSCOUT_URL;
    _cfg.authMode         = AuthMode::NONE;
    _cfg.nightscoutAuth   = "";
    _cfg.pollIntervalSec  = 60;

    _cfg.unitMode         = UnitMode::AUTO;
    _cfg.detectedMmol     = true; // Fallback until Nightscout status.json responds
    _cfg.bgUrgentLow      = 55;
    _cfg.bgTargetLow      = 70;
    _cfg.bgTargetHigh     = 180;
    _cfg.bgUrgentHigh     = 250;

    _cfg.brightness       = 85;
    _cfg.nightDimEnabled  = true;
    _cfg.nightDimStartHr  = 22;
    _cfg.nightDimEndHr    = 7;
    _cfg.nightBrightness  = 15;
    _cfg.screenFlipped    = false;
    _cfg.graphHours       = 3;

    _cfg.soundEnabled     = true;
    _cfg.soundVolume      = 65;
    _cfg.quietHoursEnabled = false;

    _cfg.tzPosix          = DEFAULT_TZ_POSIX;
}

void ConfigManager::begin() {
    setDefaults();
    load();
}

void ConfigManager::load() {
    prefs.begin(PREF_NS, true);

    _cfg.wifiSsid         = prefs.getString("ssid", _cfg.wifiSsid);
    _cfg.wifiPass         = prefs.getString("pass", _cfg.wifiPass);
    _cfg.nightscoutUrl    = prefs.getString("ns_url", _cfg.nightscoutUrl);
    _cfg.authMode         = static_cast<AuthMode>(prefs.getUChar("auth_m", static_cast<uint8_t>(_cfg.authMode)));
    _cfg.nightscoutAuth   = prefs.getString("ns_auth", _cfg.nightscoutAuth);
    _cfg.pollIntervalSec  = prefs.getUShort("poll_s", _cfg.pollIntervalSec);

    _cfg.unitMode         = static_cast<UnitMode>(prefs.getUChar("unit_m", static_cast<uint8_t>(_cfg.unitMode)));
    _cfg.detectedMmol     = prefs.getBool("det_mm", _cfg.detectedMmol);
    _cfg.bgUrgentLow      = prefs.getUShort("bg_ulow", _cfg.bgUrgentLow);
    _cfg.bgTargetLow      = prefs.getUShort("bg_tlow", _cfg.bgTargetLow);
    _cfg.bgTargetHigh     = prefs.getUShort("bg_thgh", _cfg.bgTargetHigh);
    _cfg.bgUrgentHigh     = prefs.getUShort("bg_uhgh", _cfg.bgUrgentHigh);

    _cfg.brightness       = constrain(prefs.getUChar("bright", _cfg.brightness), 10, 100);
    _cfg.nightDimEnabled  = prefs.getBool("ndim_en", _cfg.nightDimEnabled);
    _cfg.nightDimStartHr  = prefs.getUChar("ndim_st", _cfg.nightDimStartHr) % 24;
    _cfg.nightDimEndHr    = prefs.getUChar("ndim_ed", _cfg.nightDimEndHr) % 24;
    _cfg.nightBrightness  = constrain(prefs.getUChar("ndim_br", _cfg.nightBrightness), 5, 100);
    _cfg.screenFlipped    = prefs.getBool("flip", _cfg.screenFlipped);
    _cfg.graphHours       = prefs.getUChar("ghrs", _cfg.graphHours);
    if (_cfg.graphHours != 3 && _cfg.graphHours != 6 && _cfg.graphHours != 12 && _cfg.graphHours != 24) {
        _cfg.graphHours = 3;
    }

    _cfg.soundEnabled      = prefs.getBool("snd_en", _cfg.soundEnabled);
    _cfg.soundVolume       = constrain(prefs.getUChar("snd_vol", _cfg.soundVolume), 10, 100);
    _cfg.quietHoursEnabled = prefs.getBool("quiet", _cfg.quietHoursEnabled);

    _cfg.tzPosix           = prefs.getString("tz", _cfg.tzPosix);

    prefs.end();

    // Trim trailing slash from Nightscout URL
    _cfg.nightscoutUrl.trim();
    while (_cfg.nightscoutUrl.endsWith("/")) {
        _cfg.nightscoutUrl.remove(_cfg.nightscoutUrl.length() - 1);
    }
    if (_cfg.nightscoutUrl.length() == 0) {
        _cfg.nightscoutUrl = DEFAULT_NIGHTSCOUT_URL;
    }
    if (_cfg.pollIntervalSec < 15) _cfg.pollIntervalSec = 15;
    if (_cfg.pollIntervalSec > 600) _cfg.pollIntervalSec = 600;
}

void ConfigManager::save() {
    _cfg.nightscoutUrl.trim();
    while (_cfg.nightscoutUrl.endsWith("/")) {
        _cfg.nightscoutUrl.remove(_cfg.nightscoutUrl.length() - 1);
    }

    prefs.begin(PREF_NS, false);

    prefs.putString("ssid", _cfg.wifiSsid);
    prefs.putString("pass", _cfg.wifiPass);
    prefs.putString("ns_url", _cfg.nightscoutUrl);
    prefs.putUChar("auth_m", static_cast<uint8_t>(_cfg.authMode));
    prefs.putString("ns_auth", _cfg.nightscoutAuth);
    prefs.putUShort("poll_s", _cfg.pollIntervalSec);

    prefs.putUChar("unit_m", static_cast<uint8_t>(_cfg.unitMode));
    prefs.putBool("det_mm", _cfg.detectedMmol);
    prefs.putUShort("bg_ulow", _cfg.bgUrgentLow);
    prefs.putUShort("bg_tlow", _cfg.bgTargetLow);
    prefs.putUShort("bg_thgh", _cfg.bgTargetHigh);
    prefs.putUShort("bg_uhgh", _cfg.bgUrgentHigh);

    prefs.putUChar("bright", _cfg.brightness);
    prefs.putBool("ndim_en", _cfg.nightDimEnabled);
    prefs.putUChar("ndim_st", _cfg.nightDimStartHr);
    prefs.putUChar("ndim_ed", _cfg.nightDimEndHr);
    prefs.putUChar("ndim_br", _cfg.nightBrightness);
    prefs.putBool("flip", _cfg.screenFlipped);
    prefs.putUChar("ghrs", _cfg.graphHours);

    prefs.putBool("snd_en", _cfg.soundEnabled);
    prefs.putUChar("snd_vol", _cfg.soundVolume);
    prefs.putBool("quiet", _cfg.quietHoursEnabled);

    prefs.putString("tz", _cfg.tzPosix);

    prefs.end();
}

void ConfigManager::factoryReset() {
    prefs.begin(PREF_NS, false);
    prefs.clear();
    prefs.end();
    setDefaults();
}
