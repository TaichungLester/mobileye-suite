#include "ota.h"
#include <WiFi.h>
#include <HTTPClient.h>
#include <WiFiClientSecure.h>
#include <Update.h>
#include "mbedtls/sha256.h"
#include "esp_ota_ops.h"
#include "config.h"

// 覆寫 Arduino 核心的 weak 函式：不要開機就自動確認新韌體，等 MQTT 連上才確認。
// 確認前若當機重開，bootloader 也會自動退回舊版。
bool verifyRollbackLater() { return true; }

static bool pendingVerify = false;

void otaBootCheck() {
  esp_ota_img_states_t st;
  const esp_partition_t* running = esp_ota_get_running_partition();
  pendingVerify = esp_ota_get_state_partition(running, &st) == ESP_OK && st == ESP_OTA_IMG_PENDING_VERIFY;
  if (pendingVerify) Serial.println("[OTA] 新韌體開機，等待 MQTT 連線確認");
}

bool otaPendingVerify() { return pendingVerify; }

void otaConfirm() {
  if (!pendingVerify) return;
  esp_ota_mark_app_valid_cancel_rollback();
  pendingVerify = false;
  Serial.println("[OTA] 新韌體已確認");
}

void otaRollbackIfTimeout() {
  if (pendingVerify && millis() > OTA_VERIFY_TIMEOUT_MS) {
    Serial.println("[OTA] 新韌體逾時未確認，退回舊版");
    esp_ota_mark_app_invalid_rollback_and_reboot();
  }
}

const char* otaRunningPartition() {
  const esp_partition_t* p = esp_ota_get_running_partition();
  return p ? p->label : "?";
}

String otaRun(const String& url, const String& sha256hex, std::function<void(int)> progress) {
  if (sha256hex.length() != 64) return "sha256 必須是 64 字元 hex";
  bool https = url.startsWith("https://");
  if (!https && !(OTA_ALLOW_HTTP && url.startsWith("http://"))) return "只接受 https:// 網址";

  WiFiClient plain;
  WiFiClientSecure tls;
  if (https) {
    if (strlen(OTA_CA_CERT)) tls.setCACert(OTA_CA_CERT);
    else tls.setInsecure();
  }
  HTTPClient http;
  http.setTimeout(15000);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);
  if (!http.begin(https ? (WiFiClient&)tls : plain, url)) return "網址無法解析";
  int code = http.GET();
  if (code != HTTP_CODE_OK) {
    http.end();
    return "HTTP " + String(code);
  }
  int len = http.getSize();
  if (len <= 0) {
    http.end();
    return "伺服器沒有回 Content-Length";
  }
  if (!Update.begin(len)) {
    http.end();
    return String("空間不足: ") + Update.errorString();
  }

  mbedtls_sha256_context ctx;
  mbedtls_sha256_init(&ctx);
  mbedtls_sha256_starts(&ctx, 0);
  WiFiClient* s = http.getStreamPtr();
  static uint8_t buf[4096];
  int got = 0, lastPct = -1;
  uint32_t lastData = millis();
  String err;
  while (got < len) {
    size_t avail = s->available();
    if (avail) {
      int n = s->readBytes(buf, min(avail, sizeof(buf)));
      mbedtls_sha256_update(&ctx, buf, n);
      if (Update.write(buf, n) != (size_t)n) { err = String("寫入失敗: ") + Update.errorString(); break; }
      got += n;
      lastData = millis();
      int pct = (int)((int64_t)got * 100 / len) / 10 * 10;
      if (pct != lastPct) { lastPct = pct; progress(pct); }
    } else {
      if (!s->connected()) break;
      if (millis() - lastData > 20000) { err = "下載逾時"; break; }
      delay(1);
    }
  }
  uint8_t dig[32];
  mbedtls_sha256_finish(&ctx, dig);
  mbedtls_sha256_free(&ctx);
  http.end();

  if (err.isEmpty() && got != len) err = "下載不完整 " + String(got) + "/" + String(len);
  if (err.isEmpty()) {
    char hex[65];
    for (int i = 0; i < 32; i++) sprintf(&hex[i * 2], "%02x", dig[i]);
    if (!sha256hex.equalsIgnoreCase(hex)) err = String("SHA256 不符，實際 ") + hex;
  }
  if (!err.isEmpty()) {
    Update.abort();
    return err;
  }
  if (!Update.end()) return String("驗證失敗: ") + Update.errorString();
  return "";
}
