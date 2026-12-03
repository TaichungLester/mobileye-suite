// ESP32-S3 車載閘道
//   MOIS AI Camera (SAI-623N)  --UART TTL 19200-->  ESP32-S3 GPIO1(RX)/GPIO2(TX)
//   二代防夾 (0x18FFA1D9)       --CAN (listen-only)-->  ESP32-S3
//   ESP32-S3 --Wi-Fi (車上 4G 路由器)--> MQTT 後台
#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include <time.h>
#include "driver/twai.h"
#include "config.h"
#include "mois.h"
#include "ota.h"
#include "settings.h"

static WiFiClient net;
static PubSubClient mqtt(net);
static MoisParser moisParser;

static String topicStatus, topicEvent, topicOnline, topicCmd, topicOta;

// MQTT callback 只記下 OTA 要求，實際下載在 loop() 做 (callback 裡不適合跑長時間的工作)
static struct { bool pending = false; String url, sha256, version; } otaReq;
static bool rebootReq = false;
static void otaReport(const char* state, const String& msg, int pct = -1);

// ---------- 目前狀態 ----------
struct State {
  bool moisOnline = false;
  uint8_t moisErr = 0, person = 0, alarmLevel = 0, alarmRaw = 0;
  bool apOnline = false;
  uint8_t apFault = 0;
  bool apCntStuck = false;
  bool operator!=(const State& o) const {
    return moisOnline != o.moisOnline || moisErr != o.moisErr || person != o.person ||
           alarmLevel != o.alarmLevel || apOnline != o.apOnline || apFault != o.apFault ||
           apCntStuck != o.apCntStuck;
  }
};
static State cur, lastSent;
static uint32_t moisLastMs = 0, apLastMs = 0;
static uint32_t apFrames = 0;
static int16_t apCnt = -1;          // 上一包的 CAN Counter，-1 = 還沒收過
static uint8_t apCntSame = 0;       // counter 連續不變的包數
static uint32_t apCntSkips = 0;     // counter 跳號次數 (掉包)
static bool moisEverSeen = false, apEverSeen = false;
static bool canStarted = false;

// ---------- CAN ----------
static void canBegin() {
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(
      (gpio_num_t)CAN_TX_PIN, (gpio_num_t)CAN_RX_PIN,
      CAN_LISTEN_ONLY ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
  g.rx_queue_len = 64;
#if CAN_BITRATE_250K
  twai_timing_config_t t = TWAI_TIMING_CONFIG_250KBITS();
#else
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
#endif
#if DEBUG_CAN_ALL_IDS
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
#else
  // 硬體濾波只收防夾這一個 29-bit ID：單一濾波器下 ext ID 放在 code[31:3]
  twai_filter_config_t f;
  f.acceptance_code = (uint32_t)AP_CAN_ID << 3;
  f.acceptance_mask = 0x00000007;  // 只放過 RTR/保留位
  f.single_filter = true;
#endif

  if (twai_driver_install(&g, &t, &f) == ESP_OK && twai_start() == ESP_OK) {
    canStarted = true;
    Serial.println("[CAN] started");
  } else {
    Serial.println("[CAN] start FAILED");
  }
}

// ---------- 偵錯：CAN ID 統計 ----------
#if DEBUG_CAN_ALL_IDS
struct IdStat { uint32_t id; bool extd; uint8_t dlc; uint8_t data[8]; uint32_t total, window; };
static IdStat idStats[32];
static int idCount = 0;
static uint32_t idOverflow = 0;

static void idRecord(const twai_message_t& m) {
  for (int i = 0; i < idCount; i++) {
    if (idStats[i].id == m.identifier && idStats[i].extd == (bool)m.extd) {
      idStats[i].dlc = m.data_length_code;
      memcpy(idStats[i].data, m.data, 8);
      idStats[i].total++;
      idStats[i].window++;
      return;
    }
  }
  if (idCount >= 32) { idOverflow++; return; }
  IdStat& s = idStats[idCount++];
  s.id = m.identifier;
  s.extd = m.extd;
  s.dlc = m.data_length_code;
  memcpy(s.data, m.data, 8);
  s.total = s.window = 1;
}

static void idPrint(uint32_t windowMs) {
  Serial.printf("[IDS] CAN 上共 %d 個 ID%s (每 %lus 統計)\n", idCount,
                idOverflow ? " (超過 32 個，後面的沒列)" : "", (unsigned long)(windowMs / 1000));
  for (int i = 0; i < idCount; i++) {
    IdStat& s = idStats[i];
    uint32_t periodMs = s.window ? windowMs / s.window : 0;
    Serial.printf("  %s %08lX [%d]", s.extd ? "EXT" : "STD", (unsigned long)s.id, s.dlc);
    for (int b = 0; b < s.dlc && b < 8; b++) Serial.printf(" %02X", s.data[b]);
    Serial.printf("  總數=%lu 週期≈%lums\n", (unsigned long)s.total, (unsigned long)periodMs);
    s.window = 0;
  }
}
#endif

static void canPoll() {
  if (!canStarted) return;
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) {
#if DEBUG_CAN_ALL_IDS
    idRecord(m);
#endif
    if (!m.extd || m.identifier != AP_CAN_ID || m.data_length_code <= AP_CNT_BYTE_INDEX) continue;
    cur.apFault = (m.data[AP_BYTE_INDEX] >> AP_BIT_INDEX) & 0x01;

    // CAN Counter 每包 +1 (0~F 循環)：不變 => 防夾程式卡住；跳號 => 掉包
    uint8_t c = m.data[AP_CNT_BYTE_INDEX] & AP_CNT_MASK;
    if (apCnt >= 0) {
      if (c == apCnt) {
        if (apCntSame < 255) apCntSame++;
      } else {
        if (c != ((apCnt + 1) & AP_CNT_MASK)) apCntSkips++;
        apCntSame = 0;
      }
    }
    apCnt = c;
    cur.apCntStuck = apCntSame >= AP_CNT_STUCK_FRAMES;
#if DEBUG_RAW
    static uint32_t prevMs = 0;
    uint32_t t = millis();
    Serial.printf("[AP] %8lu +%3lums %08lX", (unsigned long)t, (unsigned long)(prevMs ? t - prevMs : 0),
                  (unsigned long)m.identifier);
    for (int b = 0; b < m.data_length_code; b++) Serial.printf(" %02X", m.data[b]);
    Serial.printf("  fault=%d cnt=%d%s\n", cur.apFault, c, cur.apCntStuck ? " STUCK" : "");
    prevMs = t;
#endif
    apLastMs = millis();
    apEverSeen = true;
    apFrames++;
  }
}

// ---------- MOIS ----------
static void moisPoll() {
  if (!MOIS_ENABLED) return;
  MoisFrame fr;
  while (Serial1.available()) {
#if DEBUG_RAW
    uint32_t before = moisParser.attempts;
#endif
    bool ok = moisParser.feed((uint8_t)Serial1.read(), fr);
#if DEBUG_RAW
    if (moisParser.attempts != before) {
      static uint32_t prevMs = 0;
      uint32_t t = millis();
      Serial.printf("[MOIS] %8lu +%4lums", (unsigned long)t, (unsigned long)(prevMs ? t - prevMs : 0));
      for (size_t i = 0; i < MoisParser::kLen; i++) Serial.printf(" %02X", moisParser.lastRaw[i]);
      if (moisParser.lastOk)
        Serial.printf("  OK(CRC 版本%d) err=%d person=%d lv=%d\n", moisParser.lastVariant,
                      fr.err, fr.person, fr.alarmLevel());
      else
        Serial.println(moisParser.lastRaw[12] == 0xAA && moisParser.lastRaw[13] == 0xAA ? "  CRC 錯誤" : "  格式錯誤");
      prevMs = t;
    }
#endif
    if (ok) {
      cur.moisErr = fr.err;
      cur.person = fr.person;
      cur.alarmRaw = fr.alarm;
      cur.alarmLevel = fr.alarmLevel();
      moisLastMs = millis();
      moisEverSeen = true;
    }
  }
}

// ---------- 網路 ----------
static void wifiBegin() {
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
  configTzTime(TZ_INFO, NTP_SERVER);
}

static void mqttEnsure() {
  static uint32_t lastTry = 0;
  if (WiFi.status() != WL_CONNECTED || mqtt.connected()) return;
  if (millis() - lastTry < 5000) return;
  lastTry = millis();
  String cid = String("gw-") + cfg.deviceId;
  // LWT：斷線時 broker 自動發 online=0
  if (mqtt.connect(cid.c_str(), cfg.mqttUser.c_str(), cfg.mqttPass.c_str(), topicOnline.c_str(), 1, true, "0")) {
    mqtt.publish(topicOnline.c_str(), "1", true);
    mqtt.subscribe(topicCmd.c_str(), 1);
    Serial.println("[MQTT] connected");
    if (otaPendingVerify()) {
      otaConfirm();
      otaReport("confirmed", "新韌體已連上後台，取消回滾");
    }
  }
}

// ---------- OTA / 遠端指令 ----------
// fleet/<ID>/cmd  {"ota":{"url":"https://.../gw-1.1.0.bin","sha256":"<64 hex>","version":"1.1.0"}}
//                 {"reboot":true}
// fleet/<ID>/ota  回報 {"state":"start|progress|ok|fail|skip|confirmed", ...}
static void otaReport(const char* state, const String& msg, int pct) {
  JsonDocument d;
  d["dev"] = cfg.deviceId;
  d["state"] = state;
  d["fw"] = FW_VERSION;
  if (pct >= 0) d["pct"] = pct;
  if (msg.length()) d["msg"] = msg;
  char buf[384];
  size_t n = serializeJson(d, buf, sizeof(buf));
  mqtt.publish(topicOta.c_str(), (const uint8_t*)buf, n, false);
  mqtt.loop();
  Serial.printf("[OTA] %s %s\n", state, msg.c_str());
}

static void onMqtt(char* topic, uint8_t* payload, unsigned int len) {
  JsonDocument d;
  if (deserializeJson(d, payload, len)) return;
  if (d["ota"].is<JsonObject>()) {
    otaReq.url = d["ota"]["url"] | "";
    otaReq.sha256 = d["ota"]["sha256"] | "";
    otaReq.version = d["ota"]["version"] | "";
    otaReq.pending = true;
  }
  if (d["reboot"] | false) rebootReq = true;
}

static void otaHandle() {
  if (rebootReq) {
    otaReport("reboot", "", -1);
    delay(300);
    ESP.restart();
  }
  if (!otaReq.pending) return;
  otaReq.pending = false;
  if (otaReq.version.length() && otaReq.version == FW_VERSION) {
    otaReport("skip", "已經是這個版本", -1);
    return;
  }
  if (otaPendingVerify()) {
    otaReport("fail", "目前這版還沒確認，不接受新的 OTA", -1);
    return;
  }
  otaReport("start", otaReq.url, 0);
  // 下載期間 loop() 會停住 (約數十秒)，CAN/MOIS 暫停讀取；成功後會重開機
  String err = otaRun(otaReq.url, otaReq.sha256, [](int pct) { otaReport("progress", "", pct); });
  if (err.length()) {
    otaReport("fail", err, -1);
    return;
  }
  otaReport("ok", "寫入完成，重開機", 100);
  delay(500);
  ESP.restart();
}

static void fillJson(JsonDocument& d) {
  uint32_t now = millis();
  d["dev"] = cfg.deviceId;
  time_t epoch = time(nullptr);
  if (epoch > 1700000000) d["ts"] = (uint32_t)epoch;  // NTP 已同步才帶真實時間
  d["uptime_s"] = now / 1000;

#if MOIS_ENABLED
  JsonObject mo = d["mois"].to<JsonObject>();
  mo["online"] = cur.moisOnline;
  mo["err"] = cur.moisErr;
  mo["person"] = cur.person;
  mo["alarm_lv"] = cur.alarmLevel;            // 0=區域外, 1~10
  mo["alarm_raw"] = cur.alarmRaw;
  mo["age_ms"] = moisEverSeen ? now - moisLastMs : -1;
  mo["ok"] = moisParser.okCount;
  mo["crc_err"] = moisParser.crcErrors;
  mo["frame_err"] = moisParser.framingErrors;
  JsonArray cv = mo["crc_variant"].to<JsonArray>();
  for (uint32_t h : moisParser.crcVariantHits) cv.add(h);
#endif

  JsonObject ap = d["antipinch"].to<JsonObject>();
  ap["online"] = cur.apOnline;
  ap["fault"] = cur.apFault;                  // 1=任一鏡頭失效
  ap["cnt_stuck"] = cur.apCntStuck;           // 1=還在送但 counter 不動 (當機)
  ap["counter"] = apCnt;
  ap["cnt_skip"] = apCntSkips;
  ap["age_ms"] = apEverSeen ? now - apLastMs : -1;
  ap["frames"] = apFrames;

  JsonObject gw = d["gw"].to<JsonObject>();
  gw["fw"] = FW_VERSION;
  gw["part"] = otaRunningPartition();         // app0 / app1
  gw["rssi"] = WiFi.RSSI();
  if (canStarted) {
    twai_status_info_t s;
    if (twai_get_status_info(&s) == ESP_OK) {
      gw["can_state"] = (int)s.state;
      gw["can_rx_missed"] = s.rx_missed_count;
      gw["can_bus_err"] = s.bus_error_count;
    }
  } else {
    gw["can_state"] = -1;
  }
}

static bool publish(const String& topic, bool retain) {
  if (!mqtt.connected()) return false;
  JsonDocument d;
  fillJson(d);
  char buf[768];
  size_t n = serializeJson(d, buf, sizeof(buf));
  return mqtt.publish(topic.c_str(), (const uint8_t*)buf, n, retain);
}

// ---------- main ----------
void setup() {
  Serial.begin(115200);
#if DEBUG_RAW
  // 等 USB 序列埠打開最多 3 秒，開機訊息才看得到
  while (!Serial && millis() < 3000) delay(10);
#endif
  settingsLoad();
  if (MOIS_ENABLED) Serial1.begin(MOIS_BAUD, SERIAL_8N1, MOIS_RX_PIN, MOIS_TX_PIN);

  String base = String(MQTT_TOPIC_BASE) + "/" + cfg.deviceId + "/";
  topicStatus = base + "status";
  topicEvent = base + "event";
  topicOnline = base + "online";
  topicCmd = base + "cmd";
  topicOta = base + "ota";

  Serial.printf("[BOOT] %s fw=%s part=%s wifi=%s (%s)\n", cfg.deviceId.c_str(), FW_VERSION, otaRunningPartition(),
                cfg.wifiSsid.c_str(), settingsSaved() ? "保存值" : "出廠預設");
  otaBootCheck();
  canBegin();
  wifiBegin();
  mqtt.setServer(cfg.mqttHost.c_str(), cfg.mqttPort);
  mqtt.setBufferSize(1024);
  mqtt.setCallback(onMqtt);
}

void loop() {
  moisPoll();
  canPoll();

  uint32_t now = millis();
  cur.moisOnline = moisEverSeen && (now - moisLastMs) < MOIS_TIMEOUT_MS;
  cur.apOnline = apEverSeen && (now - apLastMs) < AP_TIMEOUT_MS;

  portalPollButton();
  portalLoop();
  mqttEnsure();
  mqtt.loop();
  otaHandle();
  otaRollbackIfTimeout();

  // 狀態變化 => event (不 retain)；週期 => status (retain，後台隨時可讀到最新值)
  static uint32_t lastEvent = 0, lastStatus = 0;
#if DEBUG_RAW
  // 狀態一變就印，拔鏡頭、拔線時馬上看得到
  static State dbgPrev;
  if (cur != dbgPrev) {
    Serial.printf("[EVT] mois on=%d err=%d person=%d lv=%d | ap on=%d fault=%d stuck=%d\n",
                  cur.moisOnline, cur.moisErr, cur.person, cur.alarmLevel,
                  cur.apOnline, cur.apFault, cur.apCntStuck);
    dbgPrev = cur;
  }
#endif
  if (cur != lastSent && now - lastEvent >= EVENT_MIN_GAP_MS) {
    if (publish(topicEvent, false)) {
      lastSent = cur;
      lastEvent = now;
    }
  }
  if (now - lastStatus >= STATUS_PERIOD_MS) {
    lastStatus = now;
    publish(topicStatus, true);
    twai_status_info_t cs = {};
    if (canStarted) twai_get_status_info(&cs);
    Serial.printf("[STAT] mois on=%d err=%d person=%d lv=%d ok=%lu crc=%lu | ap on=%d fault=%d cnt=%d stuck=%d skip=%lu frames=%lu"
                  " | can %s state=%d buserr=%lu | wifi=%d mqtt=%d\n",
                  cur.moisOnline, cur.moisErr, cur.person, cur.alarmLevel,
                  (unsigned long)moisParser.okCount, (unsigned long)moisParser.crcErrors,
                  cur.apOnline, cur.apFault, apCnt, cur.apCntStuck, (unsigned long)apCntSkips,
                  (unsigned long)apFrames, canStarted ? "ok" : "FAIL", (int)cs.state,
                  (unsigned long)cs.bus_error_count, WiFi.status() == WL_CONNECTED, mqtt.connected());
#if DEBUG_CAN_ALL_IDS
    idPrint(STATUS_PERIOD_MS);
#endif
  }
}
