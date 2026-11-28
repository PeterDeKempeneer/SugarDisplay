#pragma once

#include <Arduino.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <time.h>

static constexpr size_t MAX_SGV_ENTRIES = 288; // 24 hours @ 5 min intervals

enum class TrendDirection : uint8_t {
    NONE = 0,
    DOUBLE_UP,
    SINGLE_UP,
    FORTY_FIVE_UP,
    FLAT,
    FORTY_FIVE_DOWN,
    SINGLE_DOWN,
    DOUBLE_DOWN
};

struct SgvEntry {
    uint16_t sgv;      // Blood glucose in mg/dL
    int64_t  epochSec; // Unix timestamp (seconds)
};

struct SugarSnapshot {
    bool     hasData;
    uint16_t latestSgv;          // mg/dL
    float    deltaMgdl;          // mg/dL difference from previous reading
    bool     hasDelta;
    int64_t  latestEpochSec;     // Unix timestamp of latest reading
    TrendDirection trend;

    // Optional devicestatus fields
    bool     hasIob;
    float    iob;
    bool     hasCob;
    float    cob;
    int      uploaderBattery;    // -1 if unavailable

    // History sorted oldest -> newest for fast graph rendering
    size_t   count;
    SgvEntry history[MAX_SGV_ENTRIES];

    // Connection / polling metadata
    bool     fetching;
    bool     lastFetchOk;
    int      lastHttpCode;
    char     lastError[64];
    uint32_t lastSuccessMillis;
    uint32_t version;            // Incremented whenever data updates
};

class NightscoutClient {
public:
    void begin();
    void requestImmediateFetch();
    bool fetchAll(); // Called by background network task on Core 0

    // Thread-safe snapshot copy for UI on Core 1
    void getSnapshot(SugarSnapshot& out);
    bool isFetchRequested();

    static float mgdlToMmol(float mgdl) { return mgdl / 18.0182f; }
    static TrendDirection parseDirection(const char* dirStr);
    static const char* directionLabel(TrendDirection dir);

private:
    SemaphoreHandle_t _mutex = nullptr;
    SugarSnapshot _data;
    volatile bool _fetchRequested = false;
    bool _statusLoaded = false;

    String buildEndpointUrl(const char* pathAndQuery);
    void applyAuthHeaders(class HTTPClient& http);
    static String sha1Hex(const String& input);

    bool fetchServerStatus();
    bool fetchSgvEntries();
    bool fetchDeviceStatus();
};

extern NightscoutClient nightscout;
