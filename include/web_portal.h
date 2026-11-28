#pragma once

#include <Arduino.h>

class WebPortal {
public:
    void beginStationServer(); // Start web config + mDNS on home Wi-Fi
    void beginCaptivePortal(); // Start SugarDisplay-Setup AP + captive DNS
    void stopCaptivePortal();
    void handleClient();

    bool isApActive() const { return _apActive; }
    bool consumeConfigChanged();
    bool consumeWifiChanged();
    String getApSsid() const { return "SugarDisplay-Setup"; }
    String getApIp() const;

private:
    bool _serverStarted = false;
    bool _apActive = false;
    bool _configChanged = false;
    bool _wifiChanged = false;

    void registerRoutes();
    String buildHtmlPage();
    static String htmlEscape(const String& in);
};

extern WebPortal webPortal;
