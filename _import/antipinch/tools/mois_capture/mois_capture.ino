// MOIS (航銓 SAI-623N) UART 現場錄製工具
// 板子：Waveshare ESP32-S3-RS485-CAN。MOIS TX -> GPIO1，GND 共地。不開 Wi-Fi、不碰 CAN。
// USB 序列埠 115200 輸出：
//   [MOIS] 每一包合法封包：時間、間隔、hex、CRC 版本、解析結果
//   [RAW]  不屬於合法封包的位元組（開機訊息、其他格式、雜訊）
//   [SUM]  每 10 秒統計：週期、CRC 版本、看過哪些狀態、CRC 判定進度
// 鍵盤指令（在序列埠送出）：b=切換鮑率  r=清除統計  s=立刻印統計
#include <Arduino.h>
#include "driver/gpio.h"
#include "mois.h"

#define MOIS_RX_PIN 1
#define SUMMARY_MS 10000
#define RAW_FLUSH_IDLE_MS 50

static const uint32_t kBauds[] = {19200, 9600, 38400, 57600, 115200};
static int baudIdx = 0;

static MoisParser parser;
static uint32_t lastFrameMs = 0, minGap = UINT32_MAX, maxGap = 0, gapSum = 0, gapN = 0;
static uint32_t bytesTotal = 0;
// seen[err][person][alarm]：看過的狀態組合，用來確認哪些情況已經錄到
static uint32_t seen[2][2][256];
// 三版 CRC 表只有少數狀態算出來不同（見 README）：
//   err0+人1+0x0A：原表/0x80 版 = 50，0xC2 版 = FB  => 吻合版本 2 代表 0xC2 那格才是 A6
//   err0+人1+0x0C：原表/0xC2 版 = E8，0x80 版 = CC  => 吻合版本 1 代表 0x80 那格才是 A6
// 解析器依序試原表、0x80、0xC2，所以這兩種狀態記下的版本就能判斷。
static int lv1Variant = -1, lv3Variant = -1;

// 不屬於合法封包的位元組先暫存，閒置或湊滿時印成 [RAW]
static uint8_t rawBuf[64];
static size_t rawN = 0;
static uint32_t rawLastMs = 0;

static void rawFlush() {
  if (!rawN) return;
  Serial.printf("[RAW]  %8lu %2u bytes:", (unsigned long)millis(), (unsigned)rawN);
  for (size_t i = 0; i < rawN; i++) Serial.printf(" %02X", rawBuf[i]);
  Serial.print("  |");
  for (size_t i = 0; i < rawN; i++) Serial.write(rawBuf[i] >= 32 && rawBuf[i] < 127 ? rawBuf[i] : '.');
  Serial.println("|");
  rawN = 0;
}

static void rawAdd(uint8_t b) {
  if (rawN == sizeof(rawBuf)) rawFlush();
  rawBuf[rawN++] = b;
  rawLastMs = millis();
}

// 解析器自己會重新對齊。這裡另外保留最近 14 bytes，
// 判定一包合法時，把它之前多出來的位元組當成 [RAW]。
static uint8_t window[MoisParser::kLen];
static size_t windowN = 0;

static void resetStats() {
  parser = MoisParser();
  lastFrameMs = 0; minGap = UINT32_MAX; maxGap = 0; gapSum = 0; gapN = 0; bytesTotal = 0;
  memset(seen, 0, sizeof(seen));
  lv1Variant = lv3Variant = -1;
}

static void beginUart() {
  Serial1.end();
  Serial1.begin(kBauds[baudIdx], SERIAL_8N1, MOIS_RX_PIN, -1);
  // 弱下拉：沒接時穩定為低、不收雜訊；接上 TTL 後閒置高電位會蓋過它
  gpio_pullup_dis((gpio_num_t)MOIS_RX_PIN);
  gpio_pulldown_en((gpio_num_t)MOIS_RX_PIN);
  Serial.printf("[INFO] UART RX=GPIO%d %lu 8N1\n", MOIS_RX_PIN, (unsigned long)kBauds[baudIdx]);
}

static void onByte(uint8_t b) {
  bytesTotal++;
  // 位元組先進滑動視窗，被擠出視窗的就是不屬於封包的
  if (windowN == MoisParser::kLen) {
    rawAdd(window[0]);
    memmove(window, window + 1, MoisParser::kLen - 1);
    windowN--;
  }
  window[windowN++] = b;

  uint32_t before = parser.attempts;
  MoisFrame fr;
  bool ok = parser.feed(b, fr);
  if (parser.attempts == before) return;

  uint32_t now = millis();
  if (ok) {
    rawFlush();
    windowN = 0;
    uint32_t gap = lastFrameMs ? now - lastFrameMs : 0;
    if (lastFrameMs) {
      if (gap < minGap) minGap = gap;
      if (gap > maxGap) maxGap = gap;
      gapSum += gap; gapN++;
    }
    lastFrameMs = now;
    seen[fr.err & 1][fr.person & 1][fr.alarm]++;
    if (fr.err == 0 && fr.person == 1 && fr.alarm == 0x0A) lv1Variant = parser.lastVariant;
    if (fr.err == 0 && fr.person == 1 && fr.alarm == 0x0C) lv3Variant = parser.lastVariant;
    Serial.printf("[MOIS] %8lu +%5lums", (unsigned long)now, (unsigned long)gap);
    for (size_t i = 0; i < MoisParser::kLen; i++) Serial.printf(" %02X", parser.lastRaw[i]);
    Serial.printf("  CRC版本%d err=%d 人=%d 報警=0x%02X", parser.lastVariant, fr.err, fr.person, fr.alarm);
    if (fr.alarmLevel()) Serial.printf("(%d級)", fr.alarmLevel());
    else if (fr.alarm) Serial.print("(定義外)");
    Serial.println();
  } else {
    Serial.printf("[BAD]  %8lu", (unsigned long)now);
    for (size_t i = 0; i < MoisParser::kLen; i++) Serial.printf(" %02X", parser.lastRaw[i]);
    Serial.println(parser.lastRaw[12] == 0xAA && parser.lastRaw[13] == 0xAA ? "  CRC 三版都不符" : "  結尾不是 AA AA");
  }
}

static void summary() {
  rawFlush();
  int level = gpio_get_level((gpio_num_t)MOIS_RX_PIN);
  Serial.println("------------------------------------------------------------");
  Serial.printf("[SUM] 鮑率 %lu  收到 %lu bytes  RX 目前電位=%s\n", (unsigned long)kBauds[baudIdx],
                (unsigned long)bytesTotal, level ? "高(閒置正常)" : "低(沒接/反相/RS232?)");
  Serial.printf("[SUM] 合法 %lu 包  CRC 錯 %lu  結尾錯 %lu\n", (unsigned long)parser.okCount,
                (unsigned long)parser.crcErrors, (unsigned long)parser.framingErrors);
  if (gapN)
    Serial.printf("[SUM] 間隔 平均 %lums  最短 %lums  最長 %lums\n", (unsigned long)(gapSum / gapN),
                  (unsigned long)minGap, (unsigned long)maxGap);
  Serial.printf("[SUM] CRC 版本吻合次數  原表=%lu  idx0x80改A6=%lu  idx0xC2改A6=%lu\n",
                (unsigned long)parser.crcVariantHits[0], (unsigned long)parser.crcVariantHits[1],
                (unsigned long)parser.crcVariantHits[2]);

  Serial.print("[SUM] 看過的狀態:");
  for (int e = 0; e < 2; e++)
    for (int p = 0; p < 2; p++)
      for (int a = 0; a < 256; a++)
        if (seen[e][p][a]) Serial.printf(" err%d/人%d/0x%02X×%lu", e, p, a, (unsigned long)seen[e][p][a]);
  Serial.println();

  Serial.printf("[SUM] CRC 判定：有人+1級 %s，有人+3級 %s",
                lv1Variant < 0 ? "尚未錄到" : lv1Variant == 2 ? "吻合0xC2版" : "吻合原表",
                lv3Variant < 0 ? "尚未錄到" : lv3Variant == 1 ? "吻合0x80版" : "吻合原表");
  if (lv1Variant == 2 && lv3Variant == 1) Serial.print(" => 互相矛盾，請把整段紀錄帶回分析");
  else if (lv1Variant == 2) Serial.print(" => 0xC2 那格應為 A6");
  else if (lv3Variant == 1) Serial.print(" => 0x80 那格應為 A6");
  else if (lv1Variant >= 0 && lv3Variant >= 0) Serial.print(" => PDF 原表正確");
  Serial.println();
  Serial.println("------------------------------------------------------------");
}

void setup() {
  Serial.begin(115200);
  uint32_t t = millis();
  while (!Serial && millis() - t < 3000) delay(10);
  Serial.println("\n[INFO] MOIS 錄製工具 1.0  指令: b=切換鮑率 r=清除統計 s=印統計");
  beginUart();
}

void loop() {
  while (Serial1.available()) onByte((uint8_t)Serial1.read());
  if (rawN && millis() - rawLastMs > RAW_FLUSH_IDLE_MS) rawFlush();

  static uint32_t lastSum = 0;
  if (millis() - lastSum >= SUMMARY_MS) { lastSum = millis(); summary(); }

  while (Serial.available()) {
    char c = Serial.read();
    if (c == 'b') { baudIdx = (baudIdx + 1) % (int)(sizeof(kBauds) / sizeof(kBauds[0])); resetStats(); windowN = 0; beginUart(); }
    else if (c == 'r') { resetStats(); Serial.println("[INFO] 統計已清除"); }
    else if (c == 's') summary();
  }
}
