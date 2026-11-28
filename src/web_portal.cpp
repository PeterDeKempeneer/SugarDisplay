#include "web_portal.h"
#include "config_manager.h"
#include "nightscout_client.h"
#include "board_config.h"

#include <WiFi.h>
#include <WebServer.h>
#include <DNSServer.h>
#include <ESPmDNS.h>
#include <ArduinoJson.h>

WebPortal webPortal;

static WebServer server(80);
static DNSServer dnsServer;
static const byte DNS_PORT = 53;

String WebPortal::htmlEscape(const String& in) {
    String out;
    out.reserve(in.length() + 8);
    for (size_t i = 0; i < in.length(); i++) {
        char c = in[i];
        if (c == '&')      out += "&amp;";
        else if (c == '<') out += "&lt;";
        else if (c == '>') out += "&gt;";
        else if (c == '"') out += "&quot;";
        else if (c == '\'') out += "&#39;";
        else out += c;
    }
    return out;
}

String WebPortal::getApIp() const {
    return WiFi.softAPIP().toString();
}

bool WebPortal::consumeConfigChanged() {
    if (_configChanged) {
        _configChanged = false;
        return true;
    }
    return false;
}

bool WebPortal::consumeWifiChanged() {
    if (_wifiChanged) {
        _wifiChanged = false;
        return true;
    }
    return false;
}

void WebPortal::beginCaptivePortal() {
    Serial.println("[PORTAL] Starting Captive Portal AP: SugarDisplay-Setup");
    WiFi.mode(WIFI_AP_STA);
    WiFi.softAP("SugarDisplay-Setup");
    delay(150);

    IPAddress apIp = WiFi.softAPIP();
    dnsServer.start(DNS_PORT, "*", apIp);
    _apActive = true;

    if (!_serverStarted) {
        registerRoutes();
        server.begin();
        _serverStarted = true;
    }
    Serial.printf("[PORTAL] AP ready at http://%s\n", apIp.toString().c_str());
}

void WebPortal::stopCaptivePortal() {
    if (_apActive) {
        dnsServer.stop();
        WiFi.softAPdisconnect(true);
        _apActive = false;
        Serial.println("[PORTAL] Captive Portal AP stopped");
    }
}

void WebPortal::beginStationServer() {
    if (!_serverStarted) {
        registerRoutes();
        server.begin();
        _serverStarted = true;
    }
    if (MDNS.begin("sugardisplay")) {
        MDNS.addService("http", "tcp", 80);
        Serial.println("[PORTAL] mDNS ready at http://sugardisplay.local");
    }
}

void WebPortal::handleClient() {
    if (_apActive) {
        dnsServer.processNextRequest();
    }
    if (_serverStarted) {
        server.handleClient();
    }
}

void WebPortal::registerRoutes() {
    server.on("/", HTTP_GET, [this]() {
        server.send(200, "text/html; charset=utf-8", buildHtmlPage());
    });

    server.on("/save", HTTP_POST, [this]() {
        AppConfig& cfg = configMgr.get();
        String oldSsid = cfg.wifiSsid;
        String oldPass = cfg.wifiPass;

        if (server.hasArg("ssid")) {
            cfg.wifiSsid = server.arg("ssid");
            cfg.wifiSsid.trim();
        }
        if (server.hasArg("pass")) {
            String p = server.arg("pass");
            // Keep existing password if user left the masked placeholder blank
            if (p.length() > 0 || cfg.wifiSsid != oldSsid) {
                cfg.wifiPass = p;
            }
        }
        if (server.hasArg("ns_url")) {
            cfg.nightscoutUrl = server.arg("ns_url");
            cfg.nightscoutUrl.trim();
        }
        if (server.hasArg("auth_mode")) {
            int am = server.arg("auth_mode").toInt();
            cfg.authMode = static_cast<AuthMode>(constrain(am, 0, 2));
        }
        if (server.hasArg("ns_auth")) {
            String tok = server.arg("ns_auth");
            tok.trim();
            if (cfg.authMode == AuthMode::NONE) {
                cfg.nightscoutAuth = "";
            } else if (tok.length() > 0) {
                cfg.nightscoutAuth = tok;
            }
        }
        if (server.hasArg("poll_s")) {
            cfg.pollIntervalSec = constrain(server.arg("poll_s").toInt(), 15, 600);
        }
        if (server.hasArg("unit_mode")) {
            int um = server.arg("unit_mode").toInt();
            cfg.unitMode = static_cast<UnitMode>(constrain(um, 0, 2));
        }

        // Thresholds (accepted in mg/dL)
        if (server.hasArg("bg_ulow")) cfg.bgUrgentLow  = constrain(server.arg("bg_ulow").toInt(), 35, 100);
        if (server.hasArg("bg_tlow")) cfg.bgTargetLow  = constrain(server.arg("bg_tlow").toInt(), 50, 140);
        if (server.hasArg("bg_thgh")) cfg.bgTargetHigh = constrain(server.arg("bg_thgh").toInt(), 110, 300);
        if (server.hasArg("bg_uhgh")) cfg.bgUrgentHigh = constrain(server.arg("bg_uhgh").toInt(), 160, 400);

        if (server.hasArg("bright"))  cfg.brightness      = constrain(server.arg("bright").toInt(), 10, 100);
        if (server.hasArg("ndim_st")) cfg.nightDimStartHr = server.arg("ndim_st").toInt() % 24;
        if (server.hasArg("ndim_ed")) cfg.nightDimEndHr   = server.arg("ndim_ed").toInt() % 24;
        if (server.hasArg("ndim_br")) cfg.nightBrightness = constrain(server.arg("ndim_br").toInt(), 5, 100);
        cfg.nightDimEnabled   = server.hasArg("ndim_en");
        cfg.screenFlipped     = server.hasArg("flip");
        cfg.soundEnabled      = server.hasArg("snd_en");
        cfg.quietHoursEnabled = server.hasArg("quiet");
        if (server.hasArg("snd_vol")) cfg.soundVolume = constrain(server.arg("snd_vol").toInt(), 10, 100);

        if (server.hasArg("tz_custom") && server.arg("tz_custom").length() > 0) {
            cfg.tzPosix = server.arg("tz_custom");
            cfg.tzPosix.trim();
        } else if (server.hasArg("tz_preset") && server.arg("tz_preset").length() > 0) {
            cfg.tzPosix = server.arg("tz_preset");
        }

        configMgr.save();
        _configChanged = true;

        bool wifiModified = (cfg.wifiSsid != oldSsid) || (cfg.wifiPass != oldPass) || _apActive;
        if (wifiModified && cfg.hasWifi()) {
            _wifiChanged = true;
        }

        String resp = F("<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
                        "<meta http-equiv='refresh' content='3;url=/'><style>"
                        "body{background:#0a0d14;color:#f5f7fa;font-family:system-ui,sans-serif;text-align:center;padding:40px}"
                        ".card{background:#141926;border:1px solid #232b3e;border-radius:14px;padding:24px;max-width:420px;margin:auto}"
                        "h2{color:#30d158}</style></head><body><div class='card'><h2>Settings Saved!</h2>");
        if (_wifiChanged) {
            resp += F("<p>Connecting to Wi-Fi and syncing Nightscout... You can close this page.</p>");
        } else {
            resp += F("<p>Applied live! Redirecting back in 3 seconds...</p>");
        }
        resp += F("</div></body></html>");
        server.send(200, "text/html; charset=utf-8", resp);
    });

    server.on("/api/scan", HTTP_GET, []() {
        int n = WiFi.scanNetworks();
        JsonDocument doc;
        JsonArray arr = doc.to<JsonArray>();
        for (int i = 0; i < n && i < 20; i++) {
            String ssid = WiFi.SSID(i);
            if (ssid.length() == 0) continue;
            JsonObject obj = arr.add<JsonObject>();
            obj["ssid"] = ssid;
            obj["rssi"] = WiFi.RSSI(i);
        }
        WiFi.scanDelete();
        String out;
        serializeJson(doc, out);
        server.send(200, "application/json", out);
    });

    server.on("/api/status", HTTP_GET, []() {
        SugarSnapshot snap;
        nightscout.getSnapshot(snap);
        const AppConfig& cfg = configMgr.get();
        JsonDocument doc;
        doc["board"] = BOARD_NAME;
        doc["wifi_connected"] = (WiFi.status() == WL_CONNECTED);
        doc["ip"] = WiFi.localIP().toString();
        doc["rssi"] = WiFi.RSSI();
        doc["has_data"] = snap.hasData;
        doc["sgv_mgdl"] = snap.latestSgv;
        doc["sgv_mmol"] = roundf(NightscoutClient::mgdlToMmol(snap.latestSgv) * 10.0f) / 10.0f;
        doc["units"] = cfg.useMmol() ? "mmol/L" : "mg/dL";
        doc["http_code"] = snap.lastHttpCode;
        doc["error"] = snap.lastError;
        String out;
        serializeJson(doc, out);
        server.send(200, "application/json", out);
    });

    // Captive portal redirect handler for iOS/Android/Windows
    server.onNotFound([this]() {
        if (_apActive) {
            server.sendHeader("Location", String("http://") + getApIp() + "/", true);
            server.send(302, "text/plain", "");
        } else {
            server.send(404, "text/plain", "Not Found");
        }
    });
}

String WebPortal::buildHtmlPage() {
    const AppConfig& cfg = configMgr.get();
    SugarSnapshot snap;
    nightscout.getSnapshot(snap);

    String statusLine;
    if (snap.hasData) {
        char buf[64];
        if (cfg.useMmol()) {
            snprintf(buf, sizeof(buf), "Latest: %.1f mmol/L (%s)",
                     NightscoutClient::mgdlToMmol(snap.latestSgv),
                     NightscoutClient::directionLabel(snap.trend));
        } else {
            snprintf(buf, sizeof(buf), "Latest: %u mg/dL (%s)",
                     snap.latestSgv,
                     NightscoutClient::directionLabel(snap.trend));
        }
        statusLine = String(buf);
    } else if (strlen(snap.lastError) > 0) {
        statusLine = String("Status: ") + snap.lastError;
    } else {
        statusLine = "Ready to connect";
    }

    String h;
    h.reserve(6500);
    h += F("<!DOCTYPE html><html><head><meta charset='utf-8'>"
           "<meta name='viewport' content='width=device-width,initial-scale=1'>"
           "<title>SugarDisplay Setup</title><style>"
           "*{box-sizing:border-box}body{margin:0;padding:16px;background:#0a0d14;color:#f5f7fa;"
           "font-family:system-ui,-apple-system,sans-serif;line-height:1.45}"
           ".wrap{max-width:520px;margin:0 auto}.hdr{text-align:center;margin-bottom:16px}"
           ".hdr h1{margin:0;font-size:24px;color:#30d158}.hdr p{margin:4px 0 0;color:#8e9bb5;font-size:13px}"
           ".pill{display:inline-block;margin-top:8px;padding:4px 12px;border-radius:999px;"
           "background:#141926;border:1px solid #232b3e;font-size:13px;color:#cbd5e1}"
           ".card{background:#141926;border:1px solid #232b3e;border-radius:14px;padding:16px;margin-bottom:14px}"
           ".card h2{margin:0 0 12px;font-size:15px;color:#93c5fd;text-transform:uppercase;letter-spacing:.05em}"
           "label{display:block;font-size:13px;color:#94a3b8;margin:10px 0 4px}"
           "input[type=text],input[type=password],input[type=number],select{"
           "width:100%;padding:10px 12px;border-radius:8px;border:1px solid #2d3748;"
           "background:#0f1420;color:#f8fafc;font-size:15px}"
           ".row{display:flex;gap:10px}.row>div{flex:1}"
           ".chk{display:flex;align-items:center;gap:8px;margin-top:10px;color:#e2e8f0;font-size:14px}"
           ".chk input{width:18px;height:18px}"
           "button{cursor:pointer;border:none;border-radius:10px;padding:12px 16px;font-size:15px;font-weight:600}"
           ".btn-pri{width:100%;background:#2563eb;color:#fff;margin-top:6px}"
           ".btn-sec{background:#1e293b;color:#cbd5e1;padding:8px 12px;font-size:13px;margin-top:6px}"
           ".hint{font-size:12px;color:#64748b;margin-top:4px}"
           "</style></head><body><div class='wrap'><div class='hdr'>"
           "<h1>SugarDisplay</h1><p>ESP32-S3 Nightscout Monitor</p><div class='pill'>");
    h += htmlEscape(statusLine);
    h += F("</div></div><form method='POST' action='/save'>");

    // Wi-Fi Card
    h += F("<div class='card'><h2>Wi-Fi Network</h2>"
           "<label>SSID</label><input type='text' id='ssid' name='ssid' value='");
    h += htmlEscape(cfg.wifiSsid);
    h += F("' required placeholder='Your Wi-Fi name'>"
           "<button type='button' class='btn-sec' onclick='scanWifi()'>Scan Nearby Wi-Fi</button>"
           "<div id='scanList' class='hint'></div>"
           "<label>Password</label><input type='password' name='pass' placeholder='");
    h += cfg.wifiPass.length() > 0 ? F("(unchanged - type to replace)") : F("Wi-Fi password");
    h += F("'></div>");

    // Nightscout Card
    h += F("<div class='card'><h2>Nightscout Source</h2>"
           "<label>Nightscout URL</label><input type='text' name='ns_url' value='");
    h += htmlEscape(cfg.nightscoutUrl);
    h += F("' required placeholder='https://your-nightscout-url.com'>"
           "<label>Authentication</label><select name='auth_mode'>");
    h += String("<option value='0'") + (cfg.authMode == AuthMode::NONE ? " selected" : "") + ">None (Public Read)</option>";
    h += String("<option value='1'") + (cfg.authMode == AuthMode::TOKEN ? " selected" : "") + ">Readable Access Token (?token=...)</option>";
    h += String("<option value='2'") + (cfg.authMode == AuthMode::API_SECRET ? " selected" : "") + ">API_SECRET (SHA-1 header)</option>";
    h += F("</select><label>Access Token / API Secret (if required)</label>"
           "<input type='password' name='ns_auth' placeholder='");
    h += cfg.nightscoutAuth.length() > 0 ? F("(saved - type to replace)") : F("Optional token or API_SECRET");
    h += F("'><div class='row'><div><label>Units</label><select name='unit_mode'>");
    h += String("<option value='0'") + (cfg.unitMode == UnitMode::AUTO ? " selected" : "") + ">Auto (from Nightscout)</option>";
    h += String("<option value='1'") + (cfg.unitMode == UnitMode::MMOL ? " selected" : "") + ">mmol/L</option>";
    h += String("<option value='2'") + (cfg.unitMode == UnitMode::MGDL ? " selected" : "") + ">mg/dL</option>";
    h += F("</select></div><div><label>Poll Interval (sec)</label>"
           "<input type='number' name='poll_s' min='15' max='600' value='");
    h += String(cfg.pollIntervalSec);
    h += F("'></div></div></div>");

    // Thresholds Card
    h += F("<div class='card'><h2>Glucose Thresholds (mg/dL)</h2>"
           "<div class='row'>"
           "<div><label>Urgent Low</label><input type='number' name='bg_ulow' value='");
    h += String(cfg.bgUrgentLow);
    h += F("'></div><div><label>Target Low</label><input type='number' name='bg_tlow' value='");
    h += String(cfg.bgTargetLow);
    h += F("'></div></div><div class='row'>"
           "<div><label>Target High</label><input type='number' name='bg_thgh' value='");
    h += String(cfg.bgTargetHigh);
    h += F("'></div><div><label>Urgent High</label><input type='number' name='bg_uhgh' value='");
    h += String(cfg.bgUrgentHigh);
    h += F("'></div></div><div class='hint'>Reference: 55=3.1, 70=3.9, 180=10.0, 250=13.9 mmol/L</div></div>");

    // Display & Audio Card
    h += F("<div class='card'><h2>Display, Audio & Clock</h2>"
           "<div class='row'><div><label>Day Brightness (%)</label><input type='number' name='bright' min='10' max='100' value='");
    h += String(cfg.brightness);
    h += F("'></div><div><label>Night Brightness (%)</label><input type='number' name='ndim_br' min='5' max='100' value='");
    h += String(cfg.nightBrightness);
    h += F("'></div></div><div class='row'><div><label>Night Start Hour (0-23)</label><input type='number' name='ndim_st' min='0' max='23' value='");
    h += String(cfg.nightDimStartHr);
    h += F("'></div><div><label>Night End Hour (0-23)</label><input type='number' name='ndim_ed' min='0' max='23' value='");
    h += String(cfg.nightDimEndHr);
    h += F("'></div></div>");
    h += String("<label class='chk'><input type='checkbox' name='ndim_en'") + (cfg.nightDimEnabled ? " checked" : "") + "> Enable automatic night dimming</label>";
    h += String("<label class='chk'><input type='checkbox' name='flip'") + (cfg.screenFlipped ? " checked" : "") + "> Flip screen 180&deg; (swap USB cable side)</label>";
    h += String("<label class='chk'><input type='checkbox' name='snd_en'") + (cfg.soundEnabled ? " checked" : "") + "> Enable speaker alert chimes</label>";
    h += String("<label class='chk'><input type='checkbox' name='quiet'") + (cfg.quietHoursEnabled ? " checked" : "") + "> Mute sounds during night hours</label>";
    h += F("<label>Alert Volume (%)</label><input type='number' name='snd_vol' min='10' max='100' value='");
    h += String(cfg.soundVolume);
    h += F("'><label>Timezone</label><select name='tz_preset'>");

    struct TzOpt { const char* name; const char* posix; };
    static const TzOpt tzOpts[] = {
        {"Central Europe (CET/CEST)", "CET-1CEST,M3.5.0,M10.5.0/3"},
        {"UK / Ireland (GMT/BST)",    "GMT0BST,M3.5.0/1,M10.5.0"},
        {"Eastern Europe (EET/EEST)", "EET-2EEST,M3.5.0/3,M10.5.0/4"},
        {"US Eastern (EST/EDT)",      "EST5EDT,M3.2.0,M11.1.0"},
        {"US Central (CST/CDT)",      "CST6CDT,M3.2.0,M11.1.0"},
        {"US Mountain (MST/MDT)",     "MST7MDT,M3.2.0,M11.1.0"},
        {"US Pacific (PST/PDT)",      "PST8PDT,M3.2.0,M11.1.0"},
        {"Australia East (AEST/AEDT)","AEST-10AEDT,M10.1.0,M4.1.0/3"},
        {"UTC",                       "UTC0"}
    };
    bool matchedTz = false;
    for (const auto& o : tzOpts) {
        bool sel = (cfg.tzPosix == o.posix);
        if (sel) matchedTz = true;
        h += String("<option value='") + o.posix + "'" + (sel ? " selected" : "") + ">" + o.name + "</option>";
    }
    h += F("</select><label>Custom POSIX TZ (optional override)</label>"
           "<input type='text' name='tz_custom' value='");
    if (!matchedTz) h += htmlEscape(cfg.tzPosix);
    h += F("' placeholder='Leave blank to use dropdown above'></div>");

    h += F("<button type='submit' class='btn-pri'>Save &amp; Apply</button></form></div>"
           "<script>async function scanWifi(){const el=document.getElementById('scanList');"
           "el.textContent='Scanning...';try{const r=await fetch('/api/scan');const a=await r.json();"
           "el.innerHTML='';a.forEach(n=>{const b=document.createElement('button');b.type='button';"
           "b.className='btn-sec';b.style.marginRight='6px';b.textContent=n.ssid+' ('+n.rssi+'dBm)';"
           "b.onclick=()=>{document.getElementById('ssid').value=n.ssid;};el.appendChild(b);});"
           "if(!a.length)el.textContent='No networks found.';}catch(e){el.textContent='Scan failed.';}}</script>"
           "</body></html>");

    return h;
}
