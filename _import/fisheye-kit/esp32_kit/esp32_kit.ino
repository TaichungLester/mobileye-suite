/*
 * esp32_kit - Mobileye Shield+/Fisheye field-test kit (universal, vehicle independent)
 * Board : Waveshare ESP32-S3-RS485-CAN or ESP32-S3-CAN-2CH (CAN1 = TWAI TX GPIO15 / RX GPIO16) -> JB CAN-A port
 * Build : arduino-cli, FQBN esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default (USB-OTG)
 *
 * Behaviour
 *  - Plug into the JB CAN-A port. Listens 2.5 s first (learns the side units). While a real master (ME6/ME8) is sending 0x760 the kit only listens.
 *    Unplug the master: after 1 s without a foreign 0x760 the kit becomes the master
 *    (0x700 + 0x760 + 0x703 every 74 ms). Plug the master back: the kit yields again.
 *  - Default vehicle speed 8 km/h (no phone needed). Connected-unit mask for 0x760 byte7 is learned
 *    from which side units are transmitting (0x610..0x650 -> bits 1..5), so it works on any camera layout.
 *  - Wi-Fi AP "MobileyeKit" (password mobileye) -> http://192.168.4.1 : speed slider, left/right turn
 *    (yaw rate in 0x703), display tests (0x1FF, same frames as the Shield display simulator), 0x630 tests.
 *
 *  - ESP32-S3-CAN-2CH only: CAN2 (XL2515, listen-only) reads the vehicle CAN. Recognised speed messages:
 *    RAC-700 0x0CFF0C22 (D6-D7 LE x0.01 km/h, D0-D5 wiper/R/L/high/low/brake) and J1939 CCVS PGN 65265
 *    (any source address, D1-D2 LE /256 km/h), J1939 WSI PGN 65215 (D0-D1 LE /256 km/h, used only if nothing else). Bitrate 250/500 k and crystal 8/16/20 MHz are auto-detected
 *    in the background. Fresh vehicle speed (< 500 ms) overrides the manual speed.
 *
 * Serial (USB) commands: ? status, V vehicle CAN, S <kmh>, Y <deg/s>, F auto|on|off, E 1|0 echo, W 1|0 echo vehicle,
 *   C <kbps> <mhz> force vehicle CAN config / C auto, X b0 b1 raw 0x1FF, M <hex> force unit mask.
 */
#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Preferences.h>
#include <SPI.h>
#include <mcp2515.h>
#include "driver/twai.h"
#include "me6_frames.h"

#define AP_SSID "MobileyeKit"
#define AP_PASS "mobileye"
#define PIN_TX 15
#define PIN_RX 16
#define DEFAULT_SPEED 8
#define FOREIGN_MASTER_TIMEOUT_MS 1000
#define BOOT_LISTEN_MS 2500   // learn which side units exist before the first 0x760: the JB latches the mask it sees first

static WebServer g_http(80);
static Preferences g_prefs;

// ---- state ----
static bool     g_listen = true;                 // TWAI mode
static int      g_force = 0;                     // 0 auto, 1 force master, -1 never master
static uint8_t  g_speed = DEFAULT_SPEED;
static float    g_turnYaw = 0;                   // deg/s applied while a turn is active (0 = none)
static bool     g_yawInvert = false;
static bool     g_gyroReplay = true; static int g_gyroIdx = 0;
static uint8_t  g_mask = 0x01;                   // 0x760 byte7 (learned)
static bool     g_maskLearned = false;
static uint32_t g_slotSeen[6] = {0};             // last time 0x610..0x650 (slot 1..5) was heard
static uint8_t  g_foreignMask = 0x01;
static uint8_t  g_declaredMask = 0;             // first mask we ever declared to the JB (JB latches it until power-cycled)
static uint8_t  g_stickyMask = 0x01;            // every slot ever heard since boot (never shrinks: units reboot slower than the JB)
static uint32_t g_jbHoldUntil = 0;              // after a JB reboot: hold 0x760 until the known slots are heard again
static uint32_t g_lastForeign760 = 0, g_foreignCount = 0;
static uint32_t g_last123 = 0; static uint8_t g_jb123[8] = {0};
static uint32_t g_last122 = 0; static uint8_t g_jb122[8] = {0};
static uint32_t g_last630 = 0; static uint8_t g_cam630[8] = {0};
static uint8_t  g_disp[2] = {0, 0};              // 0x1FF byte0/byte1 while display test active
static int      g_cam630Test = 0;                // 0 off, 1 normal, 2 DZ, 3 FCW
static int      g_sweep = -1;                    // -1 off, 0..15 = bit currently lit in 0x1FF (byte0 bits 0-7, then byte1 bits 0-7)
static uint32_t g_sweepNext = 0;
#define SWEEP_STEP_MS 5000
static bool     g_echo = false;
static uint32_t g_rxCount = 0, g_txCount = 0, g_t0us = 0;
static bool     g_master = false;                // currently acting as master

// ---- CAN2: vehicle CAN on the XL2515 (ESP32-S3-CAN-2CH), listen-only ----
#define V_CS 17
#define V_INT 18
#define V_SCK 21
#define V_MOSI 41
#define V_MISO 42
#define VEH_TIMEOUT_MS 500
#define VEH_PROBE_MS 1500
static SPIClass *g_vspi = nullptr;               // created in setup(): the MCP2515 ctor calls SPI begin
static MCP2515  *g_mcp = nullptr;
static bool     g_vehChip = false;               // XL2515 answered
static bool     g_vehLocked = false;             // bitrate/crystal found (frames received)
static int      g_vehCfg = 0;                    // index into VEH_CFG
static const int VEH_CFG[][2] = { {250, 16}, {500, 16}, {250, 8}, {500, 8}, {250, 20}, {500, 20} };
static uint32_t g_vehProbeNext = 0, g_vehFrames = 0, g_vehAll = 0, g_vehLastMs = 0;
static float    g_vehSpeed = 0;
static uint8_t  g_vehB0 = 0;                     // 0x760 byte0 bits from the vehicle (brake/L/R/wiper/high beam)
static char     g_vehSrc[24] = "";
static bool     g_vehEcho = false;
static bool     g_vehAck = false;                // bench only: CAN2 in normal mode so a lone USB-CAN tool gets ACKs (never transmits data)

static int16_t degToRaw(float d) { float r = d / -0.00875f; if (r > 32767) r = 32767; if (r < -32768) r = -32768; return (int16_t)r; }

static bool twaiStart(bool listen) {
  twai_stop(); twai_driver_uninstall();
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)PIN_TX, (gpio_num_t)PIN_RX, listen ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
  g.rx_queue_len = 128; g.tx_queue_len = 32;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g, &t, &f) != ESP_OK) return false;
  if (twai_start() != ESP_OK) return false;
  g_listen = listen; return true;
}

static void printFrame(const twai_message_t &m, bool tx) {
  char buf[96]; int n = snprintf(buf, sizeof buf, "id = %X, len = %d, data = ", m.identifier, m.data_length_code);
  for (int i = 0; i < m.data_length_code; i++) n += snprintf(buf + n, sizeof buf - n, "%X ", m.data[i]);
  n += snprintf(buf + n, sizeof buf - n, ", flags = %d, timestamp = %.3f\n", tx ? 1 : 0, (micros() - g_t0us) / 1e6f);
  Serial.write((const uint8_t*)buf, n);
}

static bool sendFrame(uint16_t id, uint8_t len, const uint8_t *d) {
  twai_message_t m = {}; m.identifier = id; m.data_length_code = len; memcpy(m.data, d, len);
  if (twai_transmit(&m, pdMS_TO_TICKS(5)) != ESP_OK) return false;
  g_txCount++; if (g_echo) printFrame(m, true); return true;
}

static inline uint32_t now0() { return millis(); }
static bool foreignMasterPresent() { return g_lastForeign760 && (millis() - g_lastForeign760) < FOREIGN_MASTER_TIMEOUT_MS; }

static uint8_t liveMask() { uint8_t m = 0x01; uint32_t now = millis(); for (int i = 1; i <= 5; i++) if (g_slotSeen[i] && now - g_slotSeen[i] < 2000) m |= (1 << i); return m; }
static void updateMask() {
  // JB only acknowledges the units the master declares in 0x760 byte7 and latches that at ITS boot,
  // so declare every side unit ever heard since our boot (sticky), never a shrunk mask
  if (foreignMasterPresent()) { g_mask = g_foreignMask; g_maskLearned = true; return; }
  g_stickyMask |= liveMask();
  g_mask = g_stickyMask; g_maskLearned = g_mask != 0x01;
}

static bool vehInit(int kbps, int mhz) {
  if (!g_mcp) return false;
  CAN_SPEED sp = kbps == 500 ? CAN_500KBPS : kbps == 125 ? CAN_125KBPS : CAN_250KBPS;
  CAN_CLOCK ck = mhz == 8 ? MCP_8MHZ : mhz == 20 ? MCP_20MHZ : MCP_16MHZ;
  if (g_mcp->reset() != MCP2515::ERROR_OK) return false;
  if (g_mcp->setBitrate(sp, ck) != MCP2515::ERROR_OK) return false;
  // vehicle: listen-only (never ACK / transmit). Bench with only a USB-CAN tool on CAN2: nobody ACKs, the tool
  // retransmits the same frame forever -> 'A 1' puts CAN2 in normal mode (ACKs only, the kit never queues a TX).
  return (g_vehAck ? g_mcp->setNormalMode() : g_mcp->setListenOnlyMode()) == MCP2515::ERROR_OK;
}
static bool vehFresh() { return g_vehLastMs && (millis() - g_vehLastMs) < VEH_TIMEOUT_MS; }
static void vehPoll() {
  if (!g_vehChip) return;
  uint32_t now = millis();
  if (!g_vehLocked && (int32_t)(now - g_vehProbeNext) >= 0) {        // background auto-detect, never blocks the master burst
    g_vehCfg = (g_vehCfg + 1) % 6; g_vehProbeNext = now + VEH_PROBE_MS;
    vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
  }
  // The XL2515 does not answer the MCP2515 "READ STATUS" shortcut like the original chip, so the library's
  // readMessage(&f) kept re-reading the same buffer (vehicle speed never timed out). Read CANINTF directly instead.
  struct can_frame f; int n = 0;
  while (n++ < 16) {
    uint8_t ints = g_mcp->getInterrupts();
    MCP2515::RXBn rxb;
    if (ints & MCP2515::CANINTF_RX0IF) rxb = MCP2515::RXB0; else if (ints & MCP2515::CANINTF_RX1IF) rxb = MCP2515::RXB1; else break;
    bool ok = g_mcp->readMessage(rxb, &f) == MCP2515::ERROR_OK;
    if (g_mcp->getInterrupts() & (rxb == MCP2515::RXB0 ? MCP2515::CANINTF_RX0IF : MCP2515::CANINTF_RX1IF)) g_mcp->clearInterrupts();
    if (!ok) continue;
    if (!g_vehLocked) {
      g_vehLocked = true; g_prefs.putUChar("vcfg", g_vehCfg);
      Serial.printf("# CAN2 vehicle bus locked: %d kbps, crystal %d MHz\n", VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
    }
    g_vehAll++;
    bool ext = f.can_id & CAN_EFF_FLAG; uint32_t id = f.can_id & (ext ? CAN_EFF_MASK : CAN_SFF_MASK);
    if (g_vehEcho) {
      char b[96]; int k = snprintf(b, sizeof b, "V id = %lX, len = %d, data = ", (unsigned long)id, f.can_dlc);
      for (int i = 0; i < f.can_dlc; i++) k += snprintf(b + k, sizeof b - k, "%X ", f.data[i]);
      k += snprintf(b + k, sizeof b - k, ", flags = %d, timestamp = %.3f\n", ext ? 2 : 0, (micros() - g_t0us) / 1e6f);
      Serial.write((const uint8_t*)b, k);
    }
    if (ext && id == 0x0CFF0C22UL && f.can_dlc >= 8) {                  // RAC-700 message for Mobileye
      g_vehSpeed = (f.data[6] | (f.data[7] << 8)) * 0.01f;
      uint8_t b0 = 0;
      if (f.data[3]) b0 |= 0x20; if (f.data[0]) b0 |= 0x08; if (f.data[1]) b0 |= 0x04; if (f.data[2]) b0 |= 0x02; if (f.data[5]) b0 |= 0x01;
      g_vehB0 = b0; g_vehLastMs = millis(); g_vehFrames++; strcpy(g_vehSrc, "RAC 0x0CFF0C22");
    } else if (ext && ((id >> 8) & 0xFFFF) == 0xFEF1 && f.can_dlc >= 3) { // J1939 CCVS, wheel-based vehicle speed
      uint16_t raw = f.data[1] | (f.data[2] << 8);
      if (raw < 0xFB00) { g_vehSpeed = raw / 256.0f; g_vehB0 = 0; g_vehLastMs = millis(); g_vehFrames++; snprintf(g_vehSrc, sizeof g_vehSrc, "J1939 CCVS SA%02X", (unsigned)(id & 0xFF)); }
    } else if (ext && ((id >> 8) & 0xFFFF) == 0xFEBF && f.can_dlc >= 2 && !(vehFresh() && g_vehSrc[0] != 'W')) {  // J1939 WSI (only if nothing better)
      uint16_t raw = f.data[0] | (f.data[1] << 8);
      if (raw < 0xFB00) { g_vehSpeed = raw / 256.0f; g_vehB0 = 0; g_vehLastMs = millis(); g_vehFrames++; snprintf(g_vehSrc, sizeof g_vehSrc, "WSI SA%02X", (unsigned)(id & 0xFF)); }
    }
  }
}
static uint8_t effSpeed() { if (vehFresh()) { int v = (int)(g_vehSpeed + 0.5f); return v < 0 ? 0 : v > 255 ? 255 : v; } return g_speed; }

static void sendMasterBurst() {
  updateMask();
  for (int k = 0; k < ME6_BURST_N; k++) {
    can_frame_t f = me6_burst[k];
    if (f.id != 0x700 && f.id != 0x760 && f.id != 0x703) continue;
    if (f.id == 0x760) {
      f.data[0] = vehFresh() ? g_vehB0 : 0; f.data[1] = 0xAF; f.data[2] = effSpeed(); f.data[7] = g_mask; if (!g_declaredMask) g_declaredMask = g_mask;
      if (g_turnYaw != 0) {
        // like the ME8 (docs/me8_gyro_turn_test_2026-10-16.md): byte1 bit6 = gyro available, bytes 5-6 = +yaw/0.00875
        // (left positive). The MOIS reads the turn rate from here (0x663 echo); 0x703 alone did not reach it.
        int16_t y760 = -degToRaw(g_yawInvert ? -g_turnYaw : g_turnYaw);
        f.data[1] = 0xEF; f.data[5] = (uint16_t)y760 >> 8; f.data[6] = (uint16_t)y760 & 0xFF;
      }
    }
    if (f.id == 0x703) {
      f.data[0] = 0x80;
      if (g_turnYaw != 0) {
        int16_t y = degToRaw(g_yawInvert ? -g_turnYaw : g_turnYaw);
        f.data[1] = y >> 8; f.data[2] = y; f.data[3] = 0; f.data[4] = 0; f.data[5] = 0; f.data[6] = 0;
      } else if (g_gyroReplay) { memcpy(&f.data[1], gyro_seq[g_gyroIdx], 6); g_gyroIdx = (g_gyroIdx + 1) % GYRO_SEQ_N; }
    }
    sendFrame(f.id, f.len, f.data);
  }
}

static void handleRx() {
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) {
    g_rxCount++; if (g_echo) printFrame(m, false);
    if (m.identifier == 0x760) { g_lastForeign760 = millis(); g_foreignCount++; if (m.data_length_code >= 8) g_foreignMask = m.data[7]; }
    else if (m.identifier == 0x123 && m.data_length_code >= 8) {
      if (g_last123 && millis() - g_last123 > 1500) { Serial.println("# JB 0x123 resumed after a gap (JB rebooted?)"); }
      memcpy(g_jb123, m.data, 8); g_last123 = millis();
    }
    else if (m.identifier == 0x122 && m.data_length_code >= 8) { memcpy(g_jb122, m.data, 8); g_last122 = millis(); }
    else if (m.identifier >= 0x610 && m.identifier <= 0x650 && (m.identifier & 0x00F) == 0) {
      int slot = (m.identifier - 0x600) >> 4;                    // 0x610 -> 1 ... 0x650 -> 5
      if (slot >= 1 && slot <= 5) g_slotSeen[slot] = millis();
      if (m.identifier == 0x630 && m.data_length_code >= 8) { memcpy(g_cam630, m.data, 8); g_last630 = millis(); }
    }
  }
}

// ---- web UI ----
static const char PAGE[] PROGMEM = R"HTML(<!doctype html><html lang="zh-Hant"><head><meta charset="utf-8"><meta name="viewport" content="width=device-width,initial-scale=1">
<title>Mobileye Kit</title><style>
body{font-family:system-ui,sans-serif;margin:0;padding:16px;background:#111;color:#eee}h2{margin:12px 0 6px;font-size:18px}
.card{background:#1e1e1e;border-radius:10px;padding:12px;margin-bottom:12px}button{font-size:16px;padding:12px 14px;margin:4px;border:0;border-radius:8px;background:#333;color:#eee}
button.on{background:#0a7}button.red{background:#a33}button.yel{background:#a80;color:#000}button.grn{background:#2a6}input[type=range]{width:100%}
.st{font-family:monospace;font-size:13px;white-space:pre-wrap}.ok{color:#5f5}.bad{color:#f66}
</style></head><body>
<h2>狀態</h2><div class="card st" id="st">...</div>
<h2>車速 <span id="spv"></span> km/h</h2><div class="card"><input type="range" id="sp" min="0" max="60" value="8" oninput="spv.textContent=this.value" onchange="api('set?speed='+this.value)">
<button onclick="setsp(0)">0</button><button onclick="setsp(8)">8</button><button onclick="setsp(15)">15</button><button onclick="setsp(25)">25</button></div>
<h2>轉向 (0x703 yaw rate)</h2><div class="card"><button id="tl" onclick="api('set?turn=left')">左轉</button><button id="tn" onclick="api('set?turn=none')">直行</button><button id="tr" onclick="api('set?turn=right')">右轉</button>
<br>yaw <input id="yaw" type="number" value="12" style="width:60px"> °/s <button onclick="api('set?yaw='+yaw.value)">套用</button> <button id="inv" onclick="api('set?invert=toggle')">正負號反轉</button></div>
<h2>顯示器測試 (0x1FF)</h2><div class="card"><small>實測對照 (2026-09-24)：byte0 = 顯示器 A = JB Port A (左)，byte1 = 顯示器 B = JB Port B (右)，位元相同</small><br>
顯示器 A (Port A 左)：<button class="yel" onclick="api('disp?b0=02&b1=00')">黃車</button><button class="yel" onclick="api('disp?b0=04&b1=00')">黃人</button><button class="red" onclick="api('disp?b0=08&b1=00')">紅車</button><button onclick="api('disp?b0=20&b1=00')">眼睛</button><button class="red" onclick="api('disp?b0=40&b1=00')">紅人</button><button onclick="api('disp?b0=80&b1=00')">ER</button><br>
顯示器 B (Port B 右)：<button class="yel" onclick="api('disp?b0=00&b1=02')">黃車</button><button class="yel" onclick="api('disp?b0=00&b1=04')">黃人</button><button class="red" onclick="api('disp?b0=00&b1=08')">紅車</button><button onclick="api('disp?b0=00&b1=20')">眼睛</button><button class="red" onclick="api('disp?b0=00&b1=40')">紅人</button><button onclick="api('disp?b0=00&b1=80')">ER</button><br>
<button onclick="api('disp?w=off')">全部停止</button><br>
<b>位元掃描</b> <span id="sw"></span><br><button id="swb" onclick="api('disp?sweep=1')">開始掃描 (每 5 秒一個位元)</button><button onclick="api('disp?sweep=0')">停止掃描</button><br>
原始 0x1FF: byte0 <input id="b0" value="00" style="width:40px"> byte1 <input id="b1" value="00" style="width:40px"> <button onclick="api('disp?b0='+b0.value+'&b1='+b1.value)">送出</button></div>
<h2>0x630 側鏡頭訊息模擬</h2><div class="card"><small>只在該 slot 沒有真實鏡頭時使用，否則會與鏡頭互撞</small><br>
<button onclick="api('cam?w=normal')">正常</button><button class="yel" onclick="api('cam?w=dz')">行人 DZ</button><button class="red" onclick="api('cam?w=fcw')">行人 PCW</button><button onclick="api('cam?w=off')">停止</button></div>
<h2>車輛 CAN (CAN2)</h2><div class="card"><small>實車請維持「只聽」。只有 GCAN 等測試工具接 CAN2 時才開「台架 ACK」，否則工具收不到 ACK 會一直重送。</small><br>
<button id="ak0" onclick="api('set?ack=0')">只聽 (實車)</button><button id="ak1" onclick="api('set?ack=1')">台架 ACK</button></div>
<h2>Master 模式</h2><div class="card"><button id="fa" onclick="api('set?force=auto')">自動 (ME8 在就讓)</button><button id="fo" onclick="api('set?force=on')">強制當 master</button><button id="ff" onclick="api('set?force=off')">只側錄</button></div>
<script>
function setsp(v){sp.value=v;spv.textContent=v;api('set?speed='+v)}
function api(q){fetch('/api/'+q).then(r=>r.json()).then(show)}
function show(j){
 let s='';s+=(j.master?'<span class=ok>本機正在當 master</span>':(j.foreign?'<span class=bad>偵測到真實 master (ME8/ME6)，本機只側錄</span>':(j.hold?'<span class=bad>JB 剛重新上電，等待鏡頭回來 (最多 8 秒)</span>':'<span class=bad>未當 master</span>')))+'\n';
 s+='JB 0x123: '+j.jb123+(j.jbOk?'  <span class=ok>正常</span>':'  <span class=bad>錯誤/無資料</span>')+'\n';
 if(j.master&&j.jb123!='--'&&!j.jbOk){let b0=parseInt(j.jb123.split(' ')[0],16);s+=(b0?'<span class=bad>JB 未承認全部鏡頭：JB 是在沒有 master 或遮罩不完整時開機的，請 IGN 關再開 (kit 保持通電)</span>':'<span class=bad>JB 未承認 master：請 IGN 關再開 (kit 保持通電)</span>')+'\n';}
 s+='連線遮罩 0x760[7]: 0x'+j.mask.toString(16).toUpperCase()+(j.maskLearned?' (依匯流排上的鏡頭自動學習)':' (只有 master)')+(j.maskStale?'  <span class=bad>遮罩已改變，JB 需重新上電</span>':'')+'\n';
 s+='0x630 (MOIS/corner): '+j.cam630+'\n';
 s+='車速 '+j.speed+' km/h  yaw '+j.yaw+' °/s  轉向 '+j.turn+'\nrx '+j.rx+'  tx '+j.tx+'  bus '+j.bus;
 s+='\n0x1FF 送出中: byte0=0x'+j.d0.toString(16).toUpperCase().padStart(2,'0')+' byte1=0x'+j.d1.toString(16).toUpperCase().padStart(2,'0')+'   JB 0x122: '+j.jb122;
 const NM=['','黃車','黃人','紅車','','眼睛','紅人','ER'];let a=[],b=[];for(let i=0;i<8;i++){if(j.d0&(1<<i))a.push(NM[i]||('bit'+i));if(j.d1&(1<<i))b.push(NM[i]||('bit'+i));}
 s+='\n顯示器 A: '+(a.length?'<span class=ok>'+a.join('+')+'</span>':'-')+'   顯示器 B: '+(b.length?'<span class=ok>'+b.join('+')+'</span>':'-');
 if(j.jb122!='--'){let b4=parseInt(j.jb122.split(' ')[4],16);let o=[];if(b4&8)o.push('A DZ');if(b4&0x80)o.push('A alert');if(b4&4)o.push('B DZ');if(b4&0x40)o.push('B alert');s+='\nJB J16 輸出: '+(o.length?o.join(', '):'無');}
 s+='\n車輛 CAN (CAN2): '+(!j.vChip?'無 (單 CAN 板)':(!j.vLock?'<span class=bad>偵測鮑率中 '+j.vCfg+'</span>':(j.vUse?'<span class=ok>'+j.vSrc+' '+j.vSpd+' km/h → 使用中</span>':'<span class=bad>'+j.vCfg+' 有流量('+j.vAll+') 但沒有車速訊息，使用手動車速</span>')));
 s+='\n送給 JB 的車速: '+j.eff+' km/h';
 ak0.className=j.vAck?'':'on';ak1.className=j.vAck?'on':'';
 sw.innerHTML=j.sweep>=0?('<span class=ok>目前 byte'+(j.sweep>>3)+' bit'+(j.sweep&7)+' (0x'+(1<<(j.sweep&7)).toString(16).toUpperCase().padStart(2,'0')+')</span>'):'關閉';
 swb.className=j.sweep>=0?'on':'';
 st.innerHTML=s; spv.textContent=j.speed; sp.value=j.speed;
 tl.className=j.turn=='left'?'on':'';tr.className=j.turn=='right'?'on':'';tn.className=j.turn=='none'?'on':'';
 fa.className=j.force==0?'on':'';fo.className=j.force==1?'on':'';ff.className=j.force==-1?'on':'';inv.className=j.invert?'on':'';
}
setInterval(()=>api('status'),1000);api('status');
</script></body></html>)HTML";

static String hex8(const uint8_t *d) { char b[32]; snprintf(b, sizeof b, "%02X %02X %02X %02X %02X %02X %02X %02X", d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]); return String(b); }

static void sendStatusJson() {
  twai_status_info_t s; twai_get_status_info(&s);
  bool jbFresh = g_last123 && millis() - g_last123 < 1500;
  bool jbOk = jbFresh && !(g_jb123[7] & 0x80);
  String turn = g_turnYaw > 0 ? "left" : g_turnYaw < 0 ? "right" : "none";
  String j = "{";
  j += "\"master\":" + String(g_master ? 1 : 0) + ",\"foreign\":" + String(foreignMasterPresent() ? 1 : 0);
  j += ",\"jb123\":\"" + (jbFresh ? hex8(g_jb123) : String("--")) + "\",\"jbOk\":" + String(jbOk ? 1 : 0);
  j += ",\"mask\":" + String(g_mask) + ",\"maskLearned\":" + String(g_maskLearned ? 1 : 0) + ",\"maskStale\":" + String((g_declaredMask && g_declaredMask != g_mask) ? 1 : 0) + ",\"hold\":" + String(g_jbHoldUntil ? 1 : 0);
  j += ",\"cam630\":\"" + ((g_last630 && millis() - g_last630 < 1500) ? hex8(g_cam630) : String("--")) + "\"";
  j += ",\"speed\":" + String(g_speed) + ",\"yaw\":" + String(fabsf(g_turnYaw), 1) + ",\"turn\":\"" + turn + "\"";
  j += ",\"force\":" + String(g_force) + ",\"invert\":" + String(g_yawInvert ? 1 : 0);
  j += ",\"d0\":" + String(g_disp[0]) + ",\"d1\":" + String(g_disp[1]) + ",\"sweep\":" + String(g_sweep) + ",\"jb122\":\"" + ((g_last122 && millis() - g_last122 < 1500) ? hex8(g_jb122) : String("--")) + "\"";
  j += ",\"vChip\":" + String(g_vehChip ? 1 : 0) + ",\"vLock\":" + String(g_vehLocked ? 1 : 0) + ",\"vCfg\":\"" + String(VEH_CFG[g_vehCfg][0]) + "k/" + String(VEH_CFG[g_vehCfg][1]) + "MHz\"";
  j += ",\"vAck\":" + String(g_vehAck ? 1 : 0);
  j += ",\"vUse\":" + String(vehFresh() ? 1 : 0) + ",\"vSpd\":" + String(g_vehSpeed, 1) + ",\"vSrc\":\"" + String(g_vehSrc) + "\",\"vAll\":" + String(g_vehAll) + ",\"eff\":" + String(effSpeed());
  j += ",\"rx\":" + String(g_rxCount) + ",\"tx\":" + String(g_txCount) + ",\"bus\":\"" + String(s.state == TWAI_STATE_RUNNING ? "ok" : "err") + "\"}";
  g_http.send(200, "application/json", j);
}

static float g_yawMag = 12.0f;
static void apiSet() {
  if (g_http.hasArg("speed")) { g_speed = constrain(g_http.arg("speed").toInt(), 0, 255); g_prefs.putUChar("speed", g_speed); }
  if (g_http.hasArg("yaw")) g_yawMag = fabsf(g_http.arg("yaw").toFloat());
  if (g_http.hasArg("turn")) { String t = g_http.arg("turn"); g_turnYaw = t == "left" ? g_yawMag : t == "right" ? -g_yawMag : 0; }
  if (g_http.hasArg("invert")) { g_yawInvert = !g_yawInvert; g_prefs.putBool("inv", g_yawInvert); }
  if (g_http.hasArg("ack")) { g_vehAck = g_http.arg("ack").toInt() != 0; vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]); }
  if (g_http.hasArg("force")) { String f = g_http.arg("force"); g_force = f == "on" ? 1 : f == "off" ? -1 : 0; }
  sendStatusJson();
}
static void setSweepBit() { g_disp[0] = g_sweep < 8 ? (1 << g_sweep) : 0; g_disp[1] = g_sweep >= 8 ? (1 << (g_sweep - 8)) : 0; }
static void apiDisp() {
  if (g_http.hasArg("sweep")) { g_sweep = g_http.arg("sweep").toInt() ? 0 : -1; g_sweepNext = millis() + SWEEP_STEP_MS; if (g_sweep >= 0) setSweepBit(); else g_disp[0] = g_disp[1] = 0; sendStatusJson(); return; }
  if (g_http.hasArg("b0")) { g_sweep = -1; g_disp[0] = strtoul(g_http.arg("b0").c_str(), nullptr, 16); g_disp[1] = strtoul(g_http.arg("b1").c_str(), nullptr, 16); sendStatusJson(); return; }
  g_sweep = -1;
  String w = g_http.arg("w"); g_disp[0] = g_disp[1] = 0;
  // 0x1FF bit map measured on the bench (2026-09-24), byte0 = display A, byte1 = display B:
  //   0x02 yellow vehicle, 0x04 yellow pedestrian (DZ), 0x08 red vehicle, 0x20 eye (low visibility), 0x40 red pedestrian (PCW), 0x80 ER blinking
  (void)w;   // "off" or unknown -> all zero
  sendStatusJson();
}
static void apiCam() {
  String w = g_http.arg("w"); g_cam630Test = w == "normal" ? 1 : w == "dz" ? 2 : w == "fcw" ? 3 : 0;
  sendStatusJson();
}

static void status() {
  Serial.printf("# veh=%s%.1f ", vehFresh() ? "" : "stale:", g_vehSpeed);
  Serial.printf("# master=%d foreign760=%d(%lu) force=%d speed=%u yaw=%.1f mask=0x%02X%s jb123=%s rx=%lu tx=%lu ap=%s clients=%d\n",
    g_master, foreignMasterPresent(), g_foreignCount, g_force, g_speed, g_turnYaw, g_mask, g_maskLearned ? "(learned)" : "",
    hex8(g_jb123).c_str(), g_rxCount, g_txCount, WiFi.softAPIP().toString().c_str(), WiFi.softAPgetStationNum());
}

static void handleLine(String l) {
  l.trim(); if (!l.length()) return;
  char c = toupper(l[0]); String a = l.substring(1); a.trim();
  switch (c) {
    case '?': status(); break;
    case 'S': g_speed = constrain(a.toInt(), 0, 255); g_prefs.putUChar("speed", g_speed); status(); break;
    case 'Y': g_turnYaw = a.toFloat(); status(); break;
    case 'F': g_force = a.equalsIgnoreCase("on") ? 1 : a.equalsIgnoreCase("off") ? -1 : 0; status(); break;
    case 'E': g_echo = a.toInt() != 0; break;
    case 'X': { int sp = a.indexOf(' '); g_sweep = -1; g_disp[0] = strtoul(a.c_str(), nullptr, 16); g_disp[1] = sp > 0 ? strtoul(a.substring(sp + 1).c_str(), nullptr, 16) : 0; Serial.printf("# 0x1FF %02X %02X\n", g_disp[0], g_disp[1]); break; }
    case 'V': Serial.printf("# CAN2 chip=%d locked=%d cfg=%dk/%dMHz frames=%lu speedFrames=%lu fresh=%d src=%s speed=%.2f eff=%u\n", g_vehChip, g_vehLocked, VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1], g_vehAll, g_vehFrames, vehFresh(), g_vehSrc, g_vehSpeed, effSpeed()); break;
    case 'A': g_vehAck = a.toInt() != 0; vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
              Serial.printf("# CAN2 %s\n", g_vehAck ? "BENCH ACK mode (normal, ACKs frames) - do not use on a vehicle" : "listen-only"); break;
    case 'C': if (a.equalsIgnoreCase("auto")) { g_vehLocked = false; g_vehProbeNext = 0; Serial.println("# CAN2 auto-detect restarted"); }
              else { int kb = a.toInt(), sp = a.indexOf(' '), mz = sp > 0 ? a.substring(sp + 1).toInt() : 16;
                     for (int i = 0; i < 6; i++) if (VEH_CFG[i][0] == kb && VEH_CFG[i][1] == mz) g_vehCfg = i;
                     g_vehLocked = vehInit(kb, mz); Serial.printf("# CAN2 forced %d kbps / %d MHz -> %s\n", kb, mz, g_vehLocked ? "ok" : "FAIL"); }
              break;
    case 'W': if (a.startsWith("V") || a.startsWith("v")) { g_vehEcho = a.substring(1).toInt() != 0; break; }
              g_sweep = a.toInt() ? 0 : -1; g_sweepNext = millis() + SWEEP_STEP_MS; if (g_sweep >= 0) setSweepBit(); else g_disp[0] = g_disp[1] = 0; Serial.printf("# sweep %s\n", g_sweep >= 0 ? "on" : "off"); break;
    case 'M': { uint8_t m = strtoul(a.c_str(), nullptr, 16); for (int i = 1; i <= 5; i++) g_slotSeen[i] = (m >> i) & 1 ? millis() + 86400000UL : 0; status(); break; }
    default: Serial.println("# ? V S Y F E M X W C A  (W V1 = echo vehicle frames, A 1 = CAN2 bench ACK mode)");
  }
}

void setup() {
  Serial.begin(115200); Serial.setTxTimeoutMs(2);
  uint32_t t = millis(); while (!Serial && millis() - t < 2000) {}
  g_t0us = micros();
  g_prefs.begin("kit", false);
  g_speed = g_prefs.getUChar("speed", DEFAULT_SPEED); g_yawInvert = g_prefs.getBool("inv", false);
  twaiStart(true);
  g_vspi = new SPIClass(FSPI); g_vspi->begin(V_SCK, V_MISO, V_MOSI, V_CS); pinMode(V_INT, INPUT_PULLUP);
  g_mcp = new MCP2515(V_CS, 10000000, g_vspi);
  g_vehCfg = g_prefs.getUChar("vcfg", 0) % 6;
  g_vehChip = vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
  g_vehProbeNext = millis() + VEH_PROBE_MS;
  Serial.printf("# CAN2 (XL2515) %s\n", g_vehChip ? "present, auto-detecting vehicle bus" : "not found (single-CAN board)");
  WiFi.mode(WIFI_AP); WiFi.softAP(AP_SSID, AP_PASS);
  g_http.on("/", []() { g_http.send_P(200, "text/html", PAGE); });
  g_http.on("/api/status", sendStatusJson);
  g_http.on("/api/set", apiSet);
  g_http.on("/api/disp", apiDisp);
  g_http.on("/api/cam", apiCam);
  g_http.begin();
  Serial.printf("# esp32_kit boot: listening on CAN-A, AP %s / %s at %s, default speed %u km/h\n", AP_SSID, AP_PASS, WiFi.softAPIP().toString().c_str(), g_speed);
}

void loop() {
  static String line; static uint32_t nextBurst = 0, nextAux = 0;
  handleRx();
  vehPoll();
  twai_status_info_t s; if (twai_get_status_info(&s) == ESP_OK) {
    if (s.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery(); else if (s.state == TWAI_STATE_STOPPED) twai_start();
  }
  // decide master role
  bool wantMaster = g_force == 1 || (g_force == 0 && !foreignMasterPresent() && millis() > BOOT_LISTEN_MS);
  // NOTE: pausing 0x760 while the JB reboots was tried and made it worse - the JB must boot INTO a running
  // master stream (with the full, sticky mask). So never hold off; the sticky mask alone covers unit reboots.
  g_jbHoldUntil = 0;
  static uint32_t dispOffUntil = 0; static uint8_t lastDisp = 0;
  if ((g_disp[0] | g_disp[1]) == 0 && lastDisp) dispOffUntil = now0() + 1500;   // keep sending zeros for 1.5 s after a test ends
  lastDisp = g_disp[0] | g_disp[1];
  bool wantTx = wantMaster || g_disp[0] || g_disp[1] || g_cam630Test || (int32_t)(dispOffUntil - now0()) > 0;
  if (wantTx && g_listen) { twaiStart(false); Serial.println("# -> NORMAL (transmitting)"); }
  if (!wantTx && !g_listen) { twaiStart(true); Serial.println("# -> listen-only"); }
  if (g_master != wantMaster) { g_master = wantMaster; Serial.printf("# master role %s\n", g_master ? "TAKEN (no foreign 0x760)" : "RELEASED (foreign master present)"); }

  uint32_t now = millis();
  if (g_sweep >= 0 && (int32_t)(now - g_sweepNext) >= 0) { g_sweep = (g_sweep + 1) % 16; g_sweepNext = now + SWEEP_STEP_MS; setSweepBit(); Serial.printf("# sweep bit %d -> 0x1FF %02X %02X\n", g_sweep, g_disp[0], g_disp[1]); }
  if (g_master && (int32_t)(now - nextBurst) >= 0) { nextBurst = now + ME6_PERIOD_MS; sendMasterBurst(); }
  if (!g_listen && (int32_t)(now - nextAux) >= 0) {           // display / 0x630 tests every 100 ms (like the Shield display simulator)
    nextAux = now + 100;
    // 0x1FF only while a display test runs, plus 1.5 s of zeros afterwards to clear the JB's latched state.
    // Sending 0x1FF continuously broke master recognition when the JB booted (bench, 2026-09-24).
    if (g_disp[0] || g_disp[1] || (int32_t)(dispOffUntil - now) > 0) { uint8_t d[8] = {g_disp[0], g_disp[1], 0, 0, 0, 0, 0, 0}; sendFrame(0x1FF, 8, d); }
    if (g_cam630Test) {
      static const uint8_t c630[4][8] = {{0}, {0, 0, 0, 1, 1, 0, 0, 0}, {0, 0, 0, 1, 1, 4, 0, 0}, {6, 0, 0, 1, 1, 6, 0, 0}};
      sendFrame(0x630, 8, c630[g_cam630Test]);
    }
  }
  g_http.handleClient();
  while (Serial.available()) { char ch = Serial.read(); if (ch == '\n' || ch == '\r') { handleLine(line); line = ""; } else if (line.length() < 64) line += ch; }
}
