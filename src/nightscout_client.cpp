#include "nightscout_client.h"
#include "config_manager.h"

#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>
#include <mbedtls/version.h>
#include <mbedtls/sha1.h>
#include <algorithm>

NightscoutClient nightscout;

// PSRAM-backed Stream target for HTTPClient::writeToStream()
// Automatically handles HTTP/1.1 Transfer-Encoding: chunked without using internal SRAM
class PsramSink : public Stream {
public:
    explicit PsramSink(size_t maxBytes = 262144) : _capacity(maxBytes) {
        _buf = static_cast<uint8_t*>(heap_caps_malloc(_capacity + 1, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!_buf) {
            _capacity = 32768;
            _buf = static_cast<uint8_t*>(malloc(_capacity + 1));
        }
        if (_buf) _buf[0] = '\0';
    }
    ~PsramSink() {
        if (_buf) free(_buf);
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    size_t write(uint8_t b) override {
        if (!_buf || _len >= _capacity) return 0;
        _buf[_len++] = b;
        _buf[_len] = '\0';
        return 1;
    }
    size_t write(const uint8_t* data, size_t size) override {
        if (!_buf || !data || size == 0) return 0;
        size_t avail = (_len < _capacity) ? (_capacity - _len) : 0;
        size_t n = std::min(size, avail);
        if (n > 0) {
            memcpy(_buf + _len, data, n);
            _len += n;
            _buf[_len] = '\0';
        }
        return n;
    }
    const char* c_str() const { return _buf ? reinterpret_cast<const char*>(_buf) : ""; }
    size_t length() const { return _len; }
    bool valid() const { return _buf != nullptr; }

private:
    uint8_t* _buf = nullptr;
    size_t   _len = 0;
    size_t   _capacity = 0;
};

void NightscoutClient::begin() {
    _mutex = xSemaphoreCreateMutex();
    memset(&_data, 0, sizeof(_data));
    _data.uploaderBattery = -1;
    strncpy(_data.lastError, "Waiting for Wi-Fi...", sizeof(_data.lastError) - 1);
}

void NightscoutClient::requestImmediateFetch() {
    _fetchRequested = true;
}

bool NightscoutClient::isFetchRequested() {
    if (_fetchRequested) {
        _fetchRequested = false;
        return true;
    }
    return false;
}

void NightscoutClient::getSnapshot(SugarSnapshot& out) {
    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        memcpy(&out, &_data, sizeof(SugarSnapshot));
        xSemaphoreGive(_mutex);
    }
}

TrendDirection NightscoutClient::parseDirection(const char* dirStr) {
    if (!dirStr) return TrendDirection::NONE;
    if (strcmp(dirStr, "DoubleUp") == 0)      return TrendDirection::DOUBLE_UP;
    if (strcmp(dirStr, "SingleUp") == 0)      return TrendDirection::SINGLE_UP;
    if (strcmp(dirStr, "FortyFiveUp") == 0)   return TrendDirection::FORTY_FIVE_UP;
    if (strcmp(dirStr, "Flat") == 0)          return TrendDirection::FLAT;
    if (strcmp(dirStr, "FortyFiveDown") == 0) return TrendDirection::FORTY_FIVE_DOWN;
    if (strcmp(dirStr, "SingleDown") == 0)    return TrendDirection::SINGLE_DOWN;
    if (strcmp(dirStr, "DoubleDown") == 0)    return TrendDirection::DOUBLE_DOWN;
    return TrendDirection::NONE;
}

const char* NightscoutClient::directionLabel(TrendDirection dir) {
    switch (dir) {
        case TrendDirection::DOUBLE_UP:       return "Rising fast";
        case TrendDirection::SINGLE_UP:       return "Rising";
        case TrendDirection::FORTY_FIVE_UP:   return "Rising slowly";
        case TrendDirection::FLAT:            return "Steady";
        case TrendDirection::FORTY_FIVE_DOWN: return "Falling slowly";
        case TrendDirection::SINGLE_DOWN:     return "Falling";
        case TrendDirection::DOUBLE_DOWN:     return "Falling fast";
        default:                              return "";
    }
}

String NightscoutClient::sha1Hex(const String& input) {
    uint8_t hash[20];
#if defined(MBEDTLS_VERSION_MAJOR) && (MBEDTLS_VERSION_MAJOR >= 3)
    mbedtls_sha1(reinterpret_cast<const unsigned char*>(input.c_str()), input.length(), hash);
#else
    mbedtls_sha1_ret(reinterpret_cast<const unsigned char*>(input.c_str()), input.length(), hash);
#endif
    char hex[41];
    for (int i = 0; i < 20; i++) {
        sprintf(hex + (i * 2), "%02x", hash[i]);
    }
    hex[40] = '\0';
    return String(hex);
}

String NightscoutClient::buildEndpointUrl(const char* pathAndQuery) {
    const AppConfig& cfg = configMgr.get();
    String url = cfg.nightscoutUrl;
    if (!url.startsWith("http://") && !url.startsWith("https://")) {
        url = "https://" + url;
    }
    url += pathAndQuery;
    if (cfg.authMode == AuthMode::TOKEN && cfg.nightscoutAuth.length() > 0) {
        url += (url.indexOf('?') >= 0) ? "&token=" : "?token=";
        url += cfg.nightscoutAuth;
    }
    return url;
}

void NightscoutClient::applyAuthHeaders(HTTPClient& http) {
    const AppConfig& cfg = configMgr.get();
    http.addHeader("Accept", "application/json");
    http.addHeader("Accept-Encoding", "identity");
    if (cfg.authMode == AuthMode::API_SECRET && cfg.nightscoutAuth.length() > 0) {
        http.addHeader("api-secret", sha1Hex(cfg.nightscoutAuth));
    }
}

bool NightscoutClient::fetchAll() {
    if (WiFi.status() != WL_CONNECTED) {
        if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _data.fetching = false;
            _data.lastFetchOk = false;
            strncpy(_data.lastError, "Wi-Fi disconnected", sizeof(_data.lastError) - 1);
            _data.version++;
            xSemaphoreGive(_mutex);
        }
        return false;
    }

    if (configMgr.get().nightscoutUrl.length() == 0) {
        if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _data.fetching = false;
            _data.lastFetchOk = false;
            strncpy(_data.lastError, "Set Nightscout URL in Web UI", sizeof(_data.lastError) - 1);
            _data.version++;
            xSemaphoreGive(_mutex);
        }
        return false;
    }

    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        _data.fetching = true;
        xSemaphoreGive(_mutex);
    }

    // Load server status (units + thresholds) once at startup
    if (!_statusLoaded) {
        _statusLoaded = fetchServerStatus();
    }

    bool ok = fetchSgvEntries();
    if (ok) {
        fetchDeviceStatus(); // Best-effort IOB/COB
    }

    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        _data.fetching = false;
        _data.version++;
        xSemaphoreGive(_mutex);
    }
    return ok;
}

bool NightscoutClient::fetchServerStatus() {
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(12);

    HTTPClient http;
    String url = buildEndpointUrl("/api/v1/status.json");
    if (!http.begin(client, url)) return false;

    http.setTimeout(12000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    applyAuthHeaders(http);

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        http.end();
        return false;
    }

    PsramSink sink(65536);
    int written = sink.valid() ? http.writeToStream(&sink) : -1;
    http.end();
    if (written <= 0 || sink.length() == 0) {
        Serial.printf("[NS] status.json empty stream (%d)\n", written);
        return false;
    }

    JsonDocument filter;
    filter["settings"]["units"] = true;
    filter["settings"]["thresholds"]["bgHigh"] = true;
    filter["settings"]["thresholds"]["bgTargetTop"] = true;
    filter["settings"]["thresholds"]["bgTargetBottom"] = true;
    filter["settings"]["thresholds"]["bgLow"] = true;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, sink.c_str(), sink.length(), DeserializationOption::Filter(filter));

    if (err) {
        Serial.printf("[NS] status.json parse error: %s\n", err.c_str());
        return false;
    }

    AppConfig& cfg = configMgr.get();
    bool changed = false;

    const char* units = doc["settings"]["units"] | "";
    if (strlen(units) > 0) {
        bool isMmol = (strstr(units, "mmol") != nullptr);
        if (cfg.detectedMmol != isMmol) {
            cfg.detectedMmol = isMmol;
            changed = true;
        }
        Serial.printf("[NS] Server units detected: %s (%s)\n", units, isMmol ? "mmol/L" : "mg/dL");
    }

    JsonObject th = doc["settings"]["thresholds"];
    if (!th.isNull() && cfg.unitMode == UnitMode::AUTO) {
        auto toMgdl = [](float v) -> uint16_t {
            if (v <= 0) return 0;
            // Nightscout normally stores thresholds in mg/dL, but guard against mmol values
            return (v < 35.0f) ? static_cast<uint16_t>(roundf(v * 18.0182f)) : static_cast<uint16_t>(roundf(v));
        };
        uint16_t low = toMgdl(th["bgLow"] | 0.0f);
        uint16_t tLow = toMgdl(th["bgTargetBottom"] | 0.0f);
        uint16_t tHigh = toMgdl(th["bgTargetTop"] | 0.0f);
        uint16_t high = toMgdl(th["bgHigh"] | 0.0f);

        if (low >= 30 && tLow > low && tHigh > tLow && high >= tHigh) {
            if (cfg.bgUrgentLow != low || cfg.bgTargetLow != tLow ||
                cfg.bgTargetHigh != tHigh || cfg.bgUrgentHigh != high) {
                cfg.bgUrgentLow  = low;
                cfg.bgTargetLow  = tLow;
                cfg.bgTargetHigh = tHigh;
                cfg.bgUrgentHigh = high;
                changed = true;
            }
        }
    }

    if (changed) {
        configMgr.save();
    }
    return true;
}

bool NightscoutClient::fetchSgvEntries() {
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(15);

    HTTPClient http;
    String url = buildEndpointUrl("/api/v1/entries/sgv.json?count=288");
    if (!http.begin(client, url)) {
        if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _data.lastFetchOk = false;
            _data.lastHttpCode = -1;
            strncpy(_data.lastError, "HTTP begin failed", sizeof(_data.lastError) - 1);
            xSemaphoreGive(_mutex);
        }
        return false;
    }

    http.setTimeout(15000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    applyAuthHeaders(http);

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        Serial.printf("[NS] entries HTTP error: %d\n", code);
        http.end();
        if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _data.lastFetchOk = false;
            _data.lastHttpCode = code;
            if (code == 401 || code == 403) {
                strncpy(_data.lastError, "Auth required (set token in Web UI)", sizeof(_data.lastError) - 1);
            } else if (code < 0) {
                snprintf(_data.lastError, sizeof(_data.lastError), "Network error (%d)", code);
            } else {
                snprintf(_data.lastError, sizeof(_data.lastError), "HTTP error %d", code);
            }
            xSemaphoreGive(_mutex);
        }
        return false;
    }

    // Read full response into PSRAM (automatically decodes Transfer-Encoding: chunked)
    PsramSink sink(262144);
    int written = sink.valid() ? http.writeToStream(&sink) : -1;
    http.end();
    if (written <= 0 || sink.length() == 0) {
        Serial.printf("[NS] entries empty body (%d)\n", written);
        if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _data.lastFetchOk = false;
            _data.lastHttpCode = code;
            strncpy(_data.lastError, "Empty response body", sizeof(_data.lastError) - 1);
            xSemaphoreGive(_mutex);
        }
        return false;
    }

    // Use a filter so ArduinoJson only keeps fields we actually need
    JsonDocument filter;
    filter[0]["sgv"]       = true;
    filter[0]["date"]      = true;
    filter[0]["direction"] = true;
    filter[0]["delta"]     = true;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, sink.c_str(), sink.length(), DeserializationOption::Filter(filter));

    if (err || !doc.is<JsonArray>()) {
        Serial.printf("[NS] entries JSON error: %s\n", err.c_str());
        if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _data.lastFetchOk = false;
            _data.lastHttpCode = code;
            snprintf(_data.lastError, sizeof(_data.lastError), "JSON parse error: %s", err.c_str());
            xSemaphoreGive(_mutex);
        }
        return false;
    }

    JsonArray arr = doc.as<JsonArray>();
    if (arr.size() == 0) {
        if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
            _data.lastFetchOk = true;
            _data.lastHttpCode = code;
            strncpy(_data.lastError, "No CGM entries found", sizeof(_data.lastError) - 1);
            xSemaphoreGive(_mutex);
        }
        return false;
    }

    // Collect entries into temporary array, then sort oldest -> newest
    static SgvEntry tempEntries[MAX_SGV_ENTRIES];
    size_t n = 0;

    TrendDirection latestTrend = TrendDirection::NONE;
    bool hasExplicitDelta = false;
    float explicitDelta = 0.0f;
    int64_t newestEpoch = 0;

    for (JsonObject obj : arr) {
        uint16_t sgv = obj["sgv"] | 0;
        int64_t dateMs = obj["date"] | 0LL;
        if (sgv == 0 || dateMs <= 0) continue;

        int64_t epochSec = dateMs / 1000LL;
        if (epochSec > newestEpoch) {
            newestEpoch = epochSec;
            latestTrend = parseDirection(obj["direction"] | "");
            if (!obj["delta"].isNull()) {
                explicitDelta = obj["delta"].as<float>();
                hasExplicitDelta = true;
            } else {
                hasExplicitDelta = false;
            }
        }

        if (n < MAX_SGV_ENTRIES) {
            tempEntries[n].sgv = sgv;
            tempEntries[n].epochSec = epochSec;
            n++;
        }
    }

    if (n == 0) return false;

    std::sort(tempEntries, tempEntries + n, [](const SgvEntry& a, const SgvEntry& b) {
        return a.epochSec < b.epochSec;
    });

    // Compute delta if Nightscout didn't supply one directly
    float computedDelta = explicitDelta;
    bool hasDelta = hasExplicitDelta;
    if (!hasDelta && n >= 2) {
        int64_t dt = tempEntries[n - 1].epochSec - tempEntries[n - 2].epochSec;
        if (dt > 0 && dt <= 900) { // Within 15 minutes
            computedDelta = static_cast<float>(tempEntries[n - 1].sgv) - static_cast<float>(tempEntries[n - 2].sgv);
            hasDelta = true;
        }
    }

    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(150)) == pdTRUE) {
        _data.hasData = true;
        _data.count = n;
        memcpy(_data.history, tempEntries, n * sizeof(SgvEntry));
        _data.latestSgv = tempEntries[n - 1].sgv;
        _data.latestEpochSec = tempEntries[n - 1].epochSec;
        _data.trend = latestTrend;
        _data.deltaMgdl = computedDelta;
        _data.hasDelta = hasDelta;
        _data.lastFetchOk = true;
        _data.lastHttpCode = code;
        _data.lastError[0] = '\0';
        _data.lastSuccessMillis = millis();
        xSemaphoreGive(_mutex);
    }

    Serial.printf("[NS] Fetched %u entries. Latest: %u mg/dL (%.1f mmol/L), delta=%.1f\n",
                  static_cast<unsigned>(n), tempEntries[n - 1].sgv,
                  mgdlToMmol(tempEntries[n - 1].sgv), computedDelta);
    return true;
}

bool NightscoutClient::fetchDeviceStatus() {
    WiFiClientSecure client;
    client.setInsecure();
    client.setTimeout(10);

    HTTPClient http;
    String url = buildEndpointUrl("/api/v1/devicestatus.json?count=1");
    if (!http.begin(client, url)) return false;

    http.setTimeout(10000);
    http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
    applyAuthHeaders(http);

    int code = http.GET();
    if (code != HTTP_CODE_OK) {
        http.end();
        return false;
    }

    PsramSink sink(65536);
    int written = sink.valid() ? http.writeToStream(&sink) : -1;
    http.end();
    if (written <= 0 || sink.length() == 0) return false;

    JsonDocument filter;
    filter[0]["loop"]["iob"]["iob"] = true;
    filter[0]["loop"]["cob"]["cob"] = true;
    filter[0]["openaps"]["iob"]["iob"] = true;
    filter[0]["openaps"]["suggested"]["COB"] = true;
    filter[0]["openaps"]["enacted"]["COB"] = true;
    filter[0]["uploader"]["battery"] = true;
    filter[0]["uploaderBattery"] = true;

    JsonDocument doc;
    DeserializationError err = deserializeJson(doc, sink.c_str(), sink.length(), DeserializationOption::Filter(filter));
    if (err || !doc.is<JsonArray>() || doc.size() == 0) return false;

    JsonObject ds = doc[0];
    bool hasIob = false;
    float iob = 0.0f;
    bool hasCob = false;
    float cob = 0.0f;
    int batt = -1;

    if (!ds["loop"]["iob"]["iob"].isNull()) {
        iob = ds["loop"]["iob"]["iob"].as<float>();
        hasIob = true;
    } else if (!ds["openaps"]["iob"]["iob"].isNull()) {
        iob = ds["openaps"]["iob"]["iob"].as<float>();
        hasIob = true;
    }

    if (!ds["loop"]["cob"]["cob"].isNull()) {
        cob = ds["loop"]["cob"]["cob"].as<float>();
        hasCob = true;
    } else if (!ds["openaps"]["enacted"]["COB"].isNull()) {
        cob = ds["openaps"]["enacted"]["COB"].as<float>();
        hasCob = true;
    } else if (!ds["openaps"]["suggested"]["COB"].isNull()) {
        cob = ds["openaps"]["suggested"]["COB"].as<float>();
        hasCob = true;
    }

    if (!ds["uploader"]["battery"].isNull()) {
        batt = ds["uploader"]["battery"].as<int>();
    } else if (!ds["uploaderBattery"].isNull()) {
        batt = ds["uploaderBattery"].as<int>();
    }

    if (_mutex && xSemaphoreTake(_mutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        _data.hasIob = hasIob;
        _data.iob = iob;
        _data.hasCob = hasCob;
        _data.cob = cob;
        _data.uploaderBattery = batt;
        xSemaphoreGive(_mutex);
    }
    return true;
}
