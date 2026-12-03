#include "settings.h"
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include "esp_mac.h"
#include "config.h"

Settings cfg;
static Preferences prefs;
static WebServer server(80);
static bool active = false;
static uint32_t activeSince = 0;
static bool hasSaved = false;

String macSuffix() {
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);
  char s[7];
  snprintf(s, sizeof(s), "%02X%02X%02X", mac[3], mac[4], mac[5]);
  return s;
}

void settingsLoad() {
  prefs.begin("gw", true);
  hasSaved = prefs.isKey("ssid");
  cfg.wifiSsid = prefs.getString("ssid", DEF_WIFI_SSID);
  cfg.wifiPass = prefs.getString("wpass", DEF_WIFI_PASS);
  cfg.mqttHost = prefs.getString("mhost", DEF_MQTT_HOST);
  cfg.mqttPort = prefs.getUShort("mport", DEF_MQTT_PORT);
  cfg.mqttUser = prefs.getString("muser", DEF_MQTT_USER);
  cfg.mqttPass = prefs.getString("mpass", DEF_MQTT_PASS);
  cfg.deviceId = prefs.getString("devid", String(AP_PREFIX) + macSuffix());
  prefs.end();
}

bool settingsSaved() { return hasSaved; }

// ---------- 設定網頁 ----------
static String esc(const String& s) {
  String o;
  for (char c : s) {
    if (c == '&') o += "&amp;";
    else if (c == '<') o += "&lt;";
    else if (c == '>') o += "&gt;";
    else if (c == '"') o += "&quot;";
    else o += c;
  }
  return o;
}

static bool auth() {
  if (server.authenticate(ADMIN_USER, ADMIN_PASS)) return true;
  server.requestAuthentication();
  return false;
}

static void field(String& h, const char* label, const char* name, const String& val, const char* type = "text") {
  h += "<label>" + String(label) + "<input name='" + name + "' type='" + type + "' value='" + esc(val) + "'";
  if (!strcmp(type, "password")) h += " placeholder='不變更請留空'";
  h += "></label>";
}

static void handleRoot() {
  if (!auth()) return;
  String h = F("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
               "<title>ADAS 閘道設定</title><style>body{font-family:sans-serif;max-width:420px;margin:16px auto;padding:0 12px}"
               "label{display:block;margin:10px 0}input{width:100%;padding:8px;box-sizing:border-box;font-size:16px}"
               "button{padding:10px 16px;font-size:16px;margin-top:12px}small{color:#666}</style>");
  h += "<h2>ADAS 閘道設定</h2><small>MAC " + macSuffix() + " ・ fw " FW_VERSION "</small>";
  h += "<form method=post action=/save>";
  h += "<h3>車上 Wi-Fi</h3>";
  field(h, "SSID", "ssid", cfg.wifiSsid);
  field(h, "密碼", "wpass", "", "password");
  h += "<h3>後台 MQTT</h3>";
  field(h, "主機", "mhost", cfg.mqttHost);
  field(h, "Port", "mport", String(cfg.mqttPort), "number");
  field(h, "帳號", "muser", cfg.mqttUser);
  field(h, "密碼", "mpass", "", "password");
  h += "<h3>裝置</h3>";
  field(h, "裝置編號 / 車號 (英數、- 、_)", "devid", cfg.deviceId);
  h += "<button>儲存並重開機</button></form>";
  h += "<form method=post action=/reset onsubmit=\"return confirm('清除所有保存的設定，回到出廠預設值？')\">"
       "<button>還原預設值</button></form>";
  server.send(200, "text/html; charset=utf-8", h);
}

static bool validId(const String& s) {
  if (s.isEmpty() || s.length() > 32) return false;
  for (char c : s)
    if (!isalnum((unsigned char)c) && c != '-' && c != '_') return false;
  return true;
}

static void reply(const String& msg) {
  server.send(200, "text/html; charset=utf-8",
              "<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'>"
              "<p style='font-family:sans-serif'>" + msg + "</p>");
}

static void handleSave() {
  if (!auth()) return;
  String ssid = server.arg("ssid"), devid = server.arg("devid"), host = server.arg("mhost");
  long port = server.arg("mport").toInt();
  if (ssid.isEmpty() || host.isEmpty() || port <= 0 || port > 65535 || !validId(devid)) {
    reply("欄位有誤：SSID、主機不可空白，Port 1~65535，裝置編號只能用英數、-、_（最多 32 字）。<a href=/>返回</a>");
    return;
  }
  prefs.begin("gw", false);
  prefs.putString("ssid", ssid);
  if (server.arg("wpass").length()) prefs.putString("wpass", server.arg("wpass"));
  else if (!prefs.isKey("wpass")) prefs.putString("wpass", cfg.wifiPass);
  prefs.putString("mhost", host);
  prefs.putUShort("mport", (uint16_t)port);
  prefs.putString("muser", server.arg("muser"));
  if (server.arg("mpass").length()) prefs.putString("mpass", server.arg("mpass"));
  else if (!prefs.isKey("mpass")) prefs.putString("mpass", cfg.mqttPass);
  prefs.putString("devid", devid);
  prefs.end();
  reply("已儲存，重新開機中…");
  Serial.println("[CFG] 設定已儲存，重開機");
  delay(1000);
  ESP.restart();
}

static void handleReset() {
  if (!auth()) return;
  prefs.begin("gw", false);
  prefs.clear();
  prefs.end();
  reply("已還原預設值，重新開機中…");
  Serial.println("[CFG] 已還原預設值，重開機");
  delay(1000);
  ESP.restart();
}

static void portalStart() {
  String ssid = String(AP_PREFIX) + macSuffix();
  WiFi.setAutoReconnect(false);
  WiFi.disconnect(false);
  WiFi.mode(WIFI_AP);
  WiFi.softAP(ssid.c_str(), AP_PASS);
  server.on("/", HTTP_GET, handleRoot);
  server.on("/save", HTTP_POST, handleSave);
  server.on("/reset", HTTP_POST, handleReset);
  server.onNotFound([] { server.sendHeader("Location", "/"); server.send(302); });
  server.begin();
  active = true;
  activeSince = millis();
  Serial.printf("[CFG] 設定熱點 %s 已開啟，http://%s\n", ssid.c_str(), WiFi.softAPIP().toString().c_str());
}

void portalPollButton() {
  static uint32_t pressedAt = 0;
  static bool init = false;
  if (!init) { pinMode(BOOT_BTN_PIN, INPUT_PULLUP); init = true; }
  if (active) return;
  if (digitalRead(BOOT_BTN_PIN) == LOW) {
    if (!pressedAt) pressedAt = millis();
    else if (millis() - pressedAt >= BOOT_HOLD_MS) portalStart();
  } else {
    pressedAt = 0;
  }
}

bool portalActive() { return active; }

void portalLoop() {
  if (!active) return;
  server.handleClient();
  if (millis() - activeSince > AP_TIMEOUT_MS) {
    Serial.println("[CFG] 設定熱點逾時，重開機");
    ESP.restart();
  }
}
