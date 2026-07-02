/*
 * ESP32-C3 WiFi setup via BLE + captive portal
 *
 * Normal operation (WiFi already saved):
 *   - Connects to saved router on boot
 *   - BLE always advertises as "ESP32-C3-Setup"
 *
 * Reconfigure anytime (no serial monitor needed):
 *   1. Open LightBlue → connect to "ESP32-C3-Setup"
 *   2. ESP32 starts hotspot: SSID "ESP32-C3-Setup", password "myesp123"
 *   3. Join that WiFi on your phone
 *   4. Open http://192.168.77.46
 *   5. Pick a new network or tap "Forget saved WiFi"
 *
 * PlatformIO:
 *   python -m platformio run -t upload
 *   python -m platformio device monitor -b 115200
 */

#include <WebServer.h>
#include <WiFi.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <BLEAdvertising.h>
#include <esp_system.h>
#include "wifi_store.h"

#if ARDUINO_USB_CDC_ON_BOOT
#include <USB.h>
#define LOG Serial
#else
HardwareSerial LOG(0);
#endif

static const char *AP_SSID = "ESP32-C3-Setup";
static const char *AP_PASSWORD = "myesp123";
static const char *BLE_NAME = "ESP32-C3-Setup";
static const IPAddress AP_IP(192, 168, 77, 46);
static const IPAddress AP_GATEWAY(192, 168, 77, 46);
static const IPAddress AP_SUBNET(255, 255, 255, 0);
static const char *AP_PORTAL_URL = "http://192.168.77.46";

WebServer server(80);

static bool portalActive = false;
static bool webServerStarted = false;
static bool bleStarted = false;
static bool staConnected = false;

static void startSerial() {
#if ARDUINO_USB_CDC_ON_BOOT
  LOG.begin(115200);
#else
  LOG.begin(115200, SERIAL_8N1, 21, 20);
#endif
}

static String htmlEscape(const String &input) {
  String out;
  out.reserve(input.length() + 8);
  for (size_t i = 0; i < input.length(); i++) {
    const char c = input.charAt(i);
    switch (c) {
      case '&': out += "&amp;"; break;
      case '<': out += "&lt;"; break;
      case '>': out += "&gt;"; break;
      case '"': out += "&quot;"; break;
      case '\'': out += "&#39;"; break;
      default: out += c; break;
    }
  }
  return out;
}

static String pageHead() {
  return F("<!DOCTYPE html><html lang=\"en\"><head>"
           "<meta charset=\"UTF-8\">"
           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1\">"
           "<title>ESP32-C3 WiFi Setup</title>"
           "<style>"
           ":root{color-scheme:light dark;--bg:#0f172a;--card:#111827;--text:#e5e7eb;"
           "--muted:#94a3b8;--accent:#22c55e;--border:#334155;}"
           "*{box-sizing:border-box;}"
           "body{margin:0;font-family:system-ui,sans-serif;"
           "background:linear-gradient(180deg,#020617,var(--bg));color:var(--text);"
           "min-height:100vh;padding:24px 16px 48px;}"
           ".wrap{max-width:560px;margin:0 auto;}"
           "h1{font-size:1.5rem;margin:0 0 8px;}"
           "p{color:var(--muted);line-height:1.5;}"
           ".card{background:rgba(17,24,39,0.92);border:1px solid var(--border);"
           "border-radius:16px;padding:20px;margin-top:16px;}"
           "label{display:block;font-size:0.9rem;margin-bottom:8px;color:var(--muted);}"
           "select,input[type=password],button{width:100%;font:inherit;padding:12px 14px;"
           "border-radius:10px;border:1px solid var(--border);background:#0b1220;color:var(--text);}"
           "button{margin-top:16px;background:var(--accent);color:#052e16;border:none;font-weight:600;cursor:pointer;}"
           "button.secondary{background:transparent;color:var(--text);border:1px solid var(--border);margin-top:10px;}"
           "button.danger{background:#7f1d1d;color:#fecaca;border:1px solid #991b1b;}"
           ".row{display:grid;gap:14px;}"
           ".msg{padding:12px 14px;border-radius:10px;margin-bottom:14px;border:1px solid var(--border);}"
           ".msg.ok{border-color:#166534;color:#bbf7d0;}"
           ".msg.err{border-color:#991b1b;color:#fecaca;}"
           ".msg.info{border-color:#1e40af;color:#bfdbfe;}"
           ".hint{font-size:0.85rem;color:var(--muted);margin-top:10px;}"
           "a.link{color:#86efac;}"
           "</style></head><body><div class=\"wrap\">"
           "<h1>ESP32-C3 WiFi Setup</h1>");
}

static String pageFoot() {
  return F("</div></body></html>");
}

static String pageShell(const String &subtitle, const String &body) {
  String page = pageHead();
  page += F("<p>");
  page += subtitle;
  page += F("</p>");
  page += body;
  page += pageFoot();
  return page;
}

static bool isWifiConnected() {
  return WiFi.status() == WL_CONNECTED;
}

static String savedNetworkBanner() {
  if (!WifiStore::hasCredentials()) {
    return F("<div class=\"msg info\">No WiFi saved yet. Pick a network below.</div>");
  }

  String banner = F("<div class=\"msg info\">Saved network: <strong>");
  banner += htmlEscape(WifiStore::ssid());
  banner += F("</strong>");
  if (isWifiConnected()) {
    banner += F(" — currently connected (");
    banner += WiFi.localIP().toString();
    banner += F(")");
  }
  banner += F("</div>");
  return banner;
}

static String buildSetupPage(const String &messageHtml) {
  LOG.println(F("[wifi] scanning for setup page..."));
  const int count = WiFi.scanNetworks(false, true);
  LOG.printf("[wifi] found %d networks\n", count);

  String options;
  if (count <= 0) {
    options = F("<option value=\"\">No networks found — tap Rescan</option>");
  } else {
    for (int i = 0; i < count; i++) {
      const String ssid = WiFi.SSID(i);
      if (ssid.length() == 0) {
        continue;
      }
      options += F("<option value=\"");
      options += htmlEscape(ssid);
      options += F("\"");
      if (WifiStore::hasCredentials() && ssid == WifiStore::ssid()) {
        options += F(" selected");
      }
      options += F(">");
      options += htmlEscape(ssid);
      options += F(" (");
      options += String(WiFi.RSSI(i));
      options += F(" dBm");
      if (WiFi.encryptionType(i) != WIFI_AUTH_OPEN) {
        options += F(", secured");
      }
      options += F(")</option>");
    }
  }
  WiFi.scanDelete();

  String body = messageHtml;
  body += savedNetworkBanner();
  body += F("<div class=\"card\"><form method=\"POST\" action=\"/connect\" class=\"row\">"
            "<div><label for=\"ssid\">Nearby WiFi networks</label>"
            "<select id=\"ssid\" name=\"ssid\" required>");
  body += options;
  body += F("</select></div>"
            "<div><label for=\"password\">WiFi password</label>"
            "<input id=\"password\" name=\"password\" type=\"password\" "
            "autocomplete=\"off\" placeholder=\"Leave empty for open networks\"></div>"
            "<button type=\"submit\">Connect &amp; Save</button></form>"
            "<form method=\"GET\" action=\"/\"><button class=\"secondary\" type=\"submit\">"
            "Rescan networks</button></form></div>");

  body += F("<div class=\"card\"><p class=\"hint\">Need to start over?</p>"
            "<form method=\"POST\" action=\"/reset\">"
            "<button class=\"danger\" type=\"submit\">Forget saved WiFi</button>"
            "</form></div>");

  if (isWifiConnected()) {
    body += F("<p class=\"hint\"><a class=\"link\" href=\"/status\">View connection status</a></p>");
  }

  body += F("<p class=\"hint\">Portal: <strong>");
  body += AP_PORTAL_URL;
  body += F("</strong> &middot; AP: <strong>");
  body += AP_SSID;
  body += F("</strong></p>");

  return pageShell(F("Select a WiFi network and enter its password."), body);
}

static String buildStatusPage() {
  String body;
  if (isWifiConnected()) {
    body = F("<div class=\"card\"><div class=\"msg ok\">Connected to <strong>");
    body += htmlEscape(WiFi.SSID());
    body += F("</strong></div><p class=\"hint\">IP: <strong>");
    body += WiFi.localIP().toString();
    body += F("</strong></p><p class=\"hint\">Credentials are saved for automatic reconnect on boot.</p>"
              "<p class=\"hint\"><a class=\"link\" href=\"/\">Change WiFi network</a></p></div>");
  } else if (WifiStore::hasCredentials()) {
    body = F("<div class=\"card\"><div class=\"msg err\">Saved WiFi is not reachable right now.</div>"
            "<p class=\"hint\">Saved: <strong>");
    body += htmlEscape(WifiStore::ssid());
    body += F("</strong></p><p class=\"hint\"><a class=\"link\" href=\"/\">Pick a different network</a></p></div>");
  } else {
    body = F("<div class=\"card\"><div class=\"msg info\">No WiFi configured.</div>"
            "<p class=\"hint\"><a class=\"link\" href=\"/\">Configure WiFi</a></p></div>");
  }

  body += F("<div class=\"card\"><p class=\"hint\">To reconfigure later without a PC:</p>"
            "<ol class=\"hint\"><li>Connect to <strong>");
  body += BLE_NAME;
  body += F("</strong> in LightBlue</li><li>Join hotspot <strong>");
  body += AP_SSID;
  body += F("</strong> (password <strong>");
  body += AP_PASSWORD;
  body += F("</strong>)</li><li>Open <strong>");
  body += AP_PORTAL_URL;
  body += F("</strong></li></ol></div>");

  return pageShell(F("Current WiFi status."), body);
}

static void redirectTo(const char *path) {
  server.sendHeader("Location", path, true);
  server.send(302, "text/plain", "");
}

static void handleRoot() {
  server.send(200, "text/html; charset=utf-8", buildSetupPage(""));
}

static void handleStatus() {
  server.send(200, "text/html; charset=utf-8", buildStatusPage());
}

static void handleConnect() {
  if (!server.hasArg("ssid")) {
    server.send(400, "text/plain", "Missing ssid");
    return;
  }

  const String ssid = server.arg("ssid");
  const String password = server.hasArg("password") ? server.arg("password") : "";

  if (ssid.length() == 0) {
    server.send(200, "text/html; charset=utf-8",
                buildSetupPage(F("<div class=\"msg err\">Please select a network.</div>")));
    return;
  }

  LOG.printf("[wifi] trying \"%s\"\n", ssid.c_str());

  WiFi.mode(WIFI_AP_STA);
  WiFi.begin(ssid.c_str(), password.c_str());

  const uint32_t started = millis();
  while (WiFi.status() != WL_CONNECTED && millis() - started < 20000) {
    delay(250);
    server.handleClient();
  }

  if (WiFi.status() == WL_CONNECTED) {
    LOG.printf("[wifi] connected, ip=%s\n", WiFi.localIP().toString().c_str());
    WifiStore::save(ssid, password);
    staConnected = true;
    String ok = F("<div class=\"msg ok\">Saved and connected to <strong>");
    ok += htmlEscape(ssid);
    ok += F("</strong>.</div>");
    server.send(200, "text/html; charset=utf-8", buildSetupPage(ok));
    return;
  }

  LOG.println(F("[wifi] connection failed"));
  String err = F("<div class=\"msg err\">Could not connect to <strong>");
  err += htmlEscape(ssid);
  err += F("</strong>. Check the password and try again.</div>");
  server.send(200, "text/html; charset=utf-8", buildSetupPage(err));
}

static void handleReset() {
  LOG.println(F("[wifi] forget saved credentials (web request)"));
  WifiStore::clear();
  WiFi.disconnect(true);
  staConnected = false;
  delay(200);

  server.send(200, "text/html; charset=utf-8",
              buildSetupPage(F("<div class=\"msg ok\">Saved WiFi cleared. "
                               "Pick a new network below.</div>")));
}

static void handleNotFound() {
  redirectTo("/");
}

static void startAccessPoint() {
  WiFi.mode(WIFI_AP_STA);
  WiFi.softAPConfig(AP_IP, AP_GATEWAY, AP_SUBNET);
  WiFi.softAP(AP_SSID, AP_PASSWORD);

  LOG.printf("[ap] SSID: %s  password: %s  IP: %s\n",
             AP_SSID, AP_PASSWORD, WiFi.softAPIP().toString().c_str());
}

static void registerWebRoutes() {
  if (webServerStarted) {
    return;
  }
  server.on("/", HTTP_GET, handleRoot);
  server.on("/status", HTTP_GET, handleStatus);
  server.on("/connect", HTTP_POST, handleConnect);
  server.on("/reset", HTTP_POST, handleReset);
  server.onNotFound(handleNotFound);
  webServerStarted = true;
}

static void startWebServer() {
  registerWebRoutes();
  server.begin();
  LOG.printf("[web] portal at %s\n", AP_PORTAL_URL);
}

static void startPortal() {
  LOG.println(F("[portal] starting hotspot + web portal..."));
  startAccessPoint();
  if (!portalActive) {
    startWebServer();
    portalActive = true;
  }
}

class BleServerCallbacks : public BLEServerCallbacks {
  void onConnect(BLEServer * /*server*/) override {
    LOG.println(F("[BLE] phone connected — opening setup hotspot"));
    startPortal();
  }

  void onDisconnect(BLEServer * /*server*/) override {
    LOG.println(F("[BLE] phone disconnected — BLE still advertising"));
    delay(200);
    BLEDevice::startAdvertising();
  }
};

static void startBleAdvertising() {
  if (bleStarted) {
    BLEDevice::startAdvertising();
    return;
  }

  LOG.println(F("[BLE] always on — connect via LightBlue to open setup hotspot"));

  BLEDevice::init(BLE_NAME);
  BLEServer *bleServer = BLEDevice::createServer();
  bleServer->setCallbacks(new BleServerCallbacks());

  BLEAdvertisementData advData;
  advData.setFlags(0x06);
  advData.setName(BLE_NAME);

  BLEAdvertisementData scanData;
  scanData.setName(BLE_NAME);

  BLEAdvertising *adv = BLEDevice::getAdvertising();
  adv->setAdvertisementData(advData);
  adv->setScanResponseData(scanData);
  adv->setScanResponse(true);
  adv->start();

  bleStarted = true;
}

static bool tryStoredWifi() {
  if (!WifiStore::hasCredentials()) {
    LOG.println(F("[wifi] no saved credentials"));
    return false;
  }

  LOG.printf("[wifi] connecting to saved \"%s\"...\n", WifiStore::ssid().c_str());
  if (WifiStore::connect(15000)) {
    LOG.printf("[wifi] connected, ip=%s\n", WiFi.localIP().toString().c_str());
    staConnected = true;
    WiFi.mode(WIFI_AP_STA);
    return true;
  }

  LOG.println(F("[wifi] saved network unreachable — use BLE to reconfigure"));
  WiFi.disconnect(true);
  delay(100);
  return false;
}

void setup() {
  startSerial();
  delay(1500);

  LOG.println();
  LOG.println(F("ESP32-C3 WiFi Setup"));
  LOG.printf("Chip: %s\n", ESP.getChipModel());

  tryStoredWifi();
  startBleAdvertising();

  LOG.println();
  LOG.println(F("=== Reconfigure anytime (no PC needed) ==="));
  LOG.println(F("1. LightBlue → connect to \"ESP32-C3-Setup\""));
  LOG.printf("2. Phone WiFi → join \"%s\" / \"%s\"\n", AP_SSID, AP_PASSWORD);
  LOG.printf("3. Browser → %s\n", AP_PORTAL_URL);
  LOG.println(F("4. Pick network, or tap \"Forget saved WiFi\""));
  LOG.println();
}

void loop() {
  if (portalActive) {
    server.handleClient();
  }

  if (staConnected) {
    static uint32_t lastStatusMs = 0;
    if (millis() - lastStatusMs > 60000) {
      lastStatusMs = millis();
      if (isWifiConnected()) {
        LOG.printf("[wifi] \"%s\" %s\n",
                   WiFi.SSID().c_str(),
                   WiFi.localIP().toString().c_str());
      } else {
        LOG.println(F("[wifi] reconnecting to saved network..."));
        WifiStore::connect(10000);
      }
    }
  }

  delay(5);
}
