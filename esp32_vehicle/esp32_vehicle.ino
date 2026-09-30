/*
 * esp32_vehicle - production firmware: Mobileye Fisheye side units without ME6/ME8
 * Board : Waveshare ESP32-S3-CAN-2CH
 *   CAN1 = TWAI (TX GPIO15 / RX GPIO16) -> JB CAN-A, 500 kbps. CAN1 120R jumper ON (the JB has no termination).
 *   CAN2 = XL2515 (CS17 INT18 SCK21 MOSI41 MISO42) -> vehicle CAN, LISTEN-ONLY (never ACKs, never transmits).
 * Build : arduino-cli, FQBN esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default, lib autowp-mcp2515
 *
 * Behaviour
 *  - Listens 2.5 s at boot, then acts as master (0x700 + 0x760 + 0x703 every 74 ms) unless a real master is
 *    sending 0x760 (then it only listens; takes over again 1 s after the real master disappears).
 *  - 0x760 byte7 unit mask = every side unit ever heard (0x610..0x650), never shrinks.
 *  - Vehicle speed + left/right blinkers from CAN2: RAC-700 0x0CFF0C22 (D6-D7 LE x0.01 km/h, D1 right, D2 left),
 *    J1939 CCVS PGN 65265 (D1-D2 /256), J1939 WSI PGN 65215 (D0-D1 /256, only if nothing better).
 *    Bitrate 250/500 k + crystal 8/16/20 MHz auto-detected, remembered.
 *  - Vehicle speed older than 500 ms -> 0 km/h is sent (never a stale or default speed).
 *  - 0x703 gyro: recorded ME6 sequence (no IMU on the board).
 *
 * USB serial (115200) test interface, one command per line; every test expires after 120 s:
 *   ?          one-line JSON status
 *   T <kmh>    test speed override (T -1 = off)
 *   B L|R|0    test blinker override
 *   D <b0> <b1> side-display test via 0x1FF (hex, e.g. "D 40 00" = red pedestrian on Port A; "D 0 0" = off)
 *   L 1|0      log all CAN frames (CAN1 as "id = ...", CAN2 prefixed "V ")
 *   A 1|0      CAN2 bench ACK mode (only with a lone USB-CAN tool on CAN2; not saved)
 * 0x1FF bits (byte0 = Port A left, byte1 = Port B right): 02 yellow vehicle, 04 yellow pedestrian,
 *   08 red vehicle, 20 eye, 40 red pedestrian, 80 ER.
 */
#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>
#include <Preferences.h>
#include "driver/twai.h"
#include "me6_frames.h"

#define PIN_TX 15
#define PIN_RX 16
#define V_CS 17
#define V_INT 18
#define V_SCK 21
#define V_MOSI 41
#define V_MISO 42
#define BOOT_LISTEN_MS 2500
#define FOREIGN_MASTER_TIMEOUT_MS 1000
#define VEH_TIMEOUT_MS 500
#define VEH_PROBE_MS 1500
#define TEST_TIMEOUT_MS 120000UL

static Preferences g_prefs;

// ---- CAN1 / master ----
static bool     g_listen = true, g_master = false, g_log = false;
static uint32_t g_lastForeign760 = 0, g_last123 = 0, g_rx1 = 0, g_tx1 = 0, g_t0us = 0;
static uint8_t  g_foreignMask = 0x01, g_stickyMask = 0x01, g_jb123[8] = {0};
static uint32_t g_slotSeen[6] = {0};
static int      g_gyroIdx = 0;

// ---- CAN2 / vehicle ----
static SPIClass *g_vspi = nullptr;
static MCP2515  *g_mcp = nullptr;
static bool     g_vehChip = false, g_vehLocked = false, g_vehAck = false;
static int      g_vehCfg = 0;
static const int VEH_CFG[][2] = { {250, 16}, {500, 16}, {250, 8}, {500, 8}, {250, 20}, {500, 20} };
static uint32_t g_vehProbeNext = 0, g_vehLastMs = 0, g_vehFrames = 0, g_vehSpeedFrames = 0;
static float    g_vehSpeed = 0;
static uint8_t  g_vehBlink = 0;                  // 0x760 byte0 bits: 0x04 right, 0x02 left
static char     g_vehSrc[20] = "";

// ---- test overrides (serial / phone), all expire ----
static int      g_testSpeed = -1; static uint32_t g_testSpeedUntil = 0;
static int      g_testBlink = -1; static uint32_t g_testBlinkUntil = 0;
static uint8_t  g_disp[2] = {0, 0}; static uint32_t g_dispUntil = 0, g_dispClearUntil = 0;

static bool due(uint32_t t) { return (int32_t)(millis() - t) >= 0; }
static bool foreignMaster() { return g_lastForeign760 && millis() - g_lastForeign760 < FOREIGN_MASTER_TIMEOUT_MS; }
static bool vehFresh() { return g_vehLastMs && millis() - g_vehLastMs < VEH_TIMEOUT_MS; }

static bool twaiStart(bool listen) {
  twai_stop(); twai_driver_uninstall();
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)PIN_TX, (gpio_num_t)PIN_RX, listen ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
  g.rx_queue_len = 128; g.tx_queue_len = 32;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g, &t, &f) != ESP_OK || twai_start() != ESP_OK) return false;
  g_listen = listen; return true;
}

static void logFrame(const char *pre, uint32_t id, int len, const uint8_t *d, int flags) {
  if (!g_log) return;
  char b[110]; int n = snprintf(b, sizeof b, "%sid = %lX, len = %d, data = ", pre, (unsigned long)id, len);
  for (int i = 0; i < len; i++) n += snprintf(b + n, sizeof b - n, "%X ", d[i]);
  n += snprintf(b + n, sizeof b - n, ", flags = %d, timestamp = %.3f\n", flags, (micros() - g_t0us) / 1e6f);
  Serial.write((const uint8_t*)b, n);
}

static bool send1(uint16_t id, uint8_t len, const uint8_t *d) {
  twai_message_t m = {}; m.identifier = id; m.data_length_code = len; memcpy(m.data, d, len);
  if (twai_transmit(&m, pdMS_TO_TICKS(5)) != ESP_OK) return false;
  g_tx1++; logFrame("", id, len, d, 1); return true;
}

// ---------------- CAN2 ----------------
static bool vehInit(int kbps, int mhz) {
  if (!g_mcp) return false;
  CAN_SPEED sp = kbps == 500 ? CAN_500KBPS : CAN_250KBPS;
  CAN_CLOCK ck = mhz == 8 ? MCP_8MHZ : mhz == 20 ? MCP_20MHZ : MCP_16MHZ;
  if (g_mcp->reset() != MCP2515::ERROR_OK || g_mcp->setBitrate(sp, ck) != MCP2515::ERROR_OK) return false;
  return (g_vehAck ? g_mcp->setNormalMode() : g_mcp->setListenOnlyMode()) == MCP2515::ERROR_OK;
}

static void vehPoll() {
  if (!g_vehChip) return;
  if (!g_vehLocked && due(g_vehProbeNext)) {           // background auto-detect
    g_vehCfg = (g_vehCfg + 1) % 6; g_vehProbeNext = millis() + VEH_PROBE_MS;
    vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
  }
  struct can_frame f;
  for (int n = 0; n < 16; n++) {
    uint8_t ints = g_mcp->getInterrupts();               // XL2515: read CANINTF, not the READ STATUS shortcut
    MCP2515::RXBn rxb;
    if (ints & MCP2515::CANINTF_RX0IF) rxb = MCP2515::RXB0; else if (ints & MCP2515::CANINTF_RX1IF) rxb = MCP2515::RXB1; else break;
    bool ok = g_mcp->readMessage(rxb, &f) == MCP2515::ERROR_OK;
    if (g_mcp->getInterrupts() & (rxb == MCP2515::RXB0 ? MCP2515::CANINTF_RX0IF : MCP2515::CANINTF_RX1IF)) g_mcp->clearInterrupts();
    if (!ok) continue;
    if (!g_vehLocked) { g_vehLocked = true; g_prefs.putUChar("vcfg", g_vehCfg); }
    g_vehFrames++;
    bool ext = f.can_id & CAN_EFF_FLAG; uint32_t id = f.can_id & (ext ? CAN_EFF_MASK : CAN_SFF_MASK);
    logFrame("V ", id, f.can_dlc, f.data, ext ? 2 : 0);
    if (!ext) continue;
    if (id == 0x0CFF0C22UL && f.can_dlc >= 8) {                                   // RAC-700
      g_vehSpeed = (f.data[6] | (f.data[7] << 8)) * 0.01f;
      g_vehBlink = (f.data[1] ? 0x04 : 0) | (f.data[2] ? 0x02 : 0);
      g_vehLastMs = millis(); g_vehSpeedFrames++; strcpy(g_vehSrc, "RAC");
    } else if (((id >> 8) & 0xFFFF) == 0xFEF1 && f.can_dlc >= 3) {                 // J1939 CCVS
      uint16_t raw = f.data[1] | (f.data[2] << 8);
      if (raw < 0xFB00) { g_vehSpeed = raw / 256.0f; g_vehBlink = 0; g_vehLastMs = millis(); g_vehSpeedFrames++; strcpy(g_vehSrc, "CCVS"); }
    } else if (((id >> 8) & 0xFFFF) == 0xFEBF && f.can_dlc >= 2 && !(vehFresh() && strcmp(g_vehSrc, "WSI"))) {  // J1939 WSI
      uint16_t raw = f.data[0] | (f.data[1] << 8);
      if (raw < 0xFB00) { g_vehSpeed = raw / 256.0f; g_vehBlink = 0; g_vehLastMs = millis(); g_vehSpeedFrames++; strcpy(g_vehSrc, "WSI"); }
    }
  }
}

static uint8_t outSpeed() {
  if (g_testSpeed >= 0) return g_testSpeed;
  if (!vehFresh()) return 0;                            // no stale / default speed on a vehicle
  int v = (int)(g_vehSpeed + 0.5f); return v < 0 ? 0 : v > 255 ? 255 : v;
}
static uint8_t outBlink() { if (g_testBlink >= 0) return g_testBlink; return vehFresh() ? g_vehBlink : 0; }

// ---------------- CAN1 ----------------
static void rx1() {
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) {
    g_rx1++; logFrame("", m.identifier, m.data_length_code, m.data, 0);
    if (m.identifier == 0x760) { g_lastForeign760 = millis(); if (m.data_length_code >= 8) g_foreignMask = m.data[7]; }
    else if (m.identifier == 0x123 && m.data_length_code >= 8) { memcpy(g_jb123, m.data, 8); g_last123 = millis(); }
    else if (m.identifier >= 0x610 && m.identifier <= 0x650 && (m.identifier & 0xF) == 0) g_slotSeen[(m.identifier - 0x600) >> 4] = millis();
  }
}

static void masterBurst() {
  uint32_t now = millis();
  for (int i = 1; i <= 5; i++) if (g_slotSeen[i] && now - g_slotSeen[i] < 2000) g_stickyMask |= 1 << i;
  for (int k = 0; k < ME6_BURST_N; k++) {
    can_frame_t f = me6_burst[k];
    if (f.id == 0x760) { f.data[0] = outBlink(); f.data[1] = 0xAF; f.data[2] = outSpeed(); f.data[7] = g_stickyMask; }
    else if (f.id == 0x703) { f.data[0] = 0x80; memcpy(&f.data[1], gyro_seq[g_gyroIdx], 6); g_gyroIdx = (g_gyroIdx + 1) % GYRO_SEQ_N; }
    else if (f.id != 0x700) continue;
    send1(f.id, f.len, f.data);
  }
}

static void status() {
  bool jbFresh = g_last123 && millis() - g_last123 < 1500;
  Serial.printf("{\"master\":%d,\"foreignMaster\":%d,\"jb123\":\"%02X %02X %02X %02X %02X %02X %02X %02X\",\"jbOk\":%d,\"mask\":%u,"
                "\"veh\":{\"chip\":%d,\"locked\":%d,\"kbps\":%d,\"fresh\":%d,\"src\":\"%s\",\"speed\":%.1f,\"blink\":%u,\"frames\":%lu,\"ack\":%d},"
                "\"out\":{\"speed\":%u,\"blink\":%u},\"test\":{\"speed\":%d,\"blink\":%d,\"disp\":\"%02X %02X\"},\"rx1\":%lu,\"tx1\":%lu,\"uptime\":%lu}\n",
    g_master, foreignMaster(), g_jb123[0], g_jb123[1], g_jb123[2], g_jb123[3], g_jb123[4], g_jb123[5], g_jb123[6], g_jb123[7],
    jbFresh && !(g_jb123[7] & 0x80), g_stickyMask,
    g_vehChip, g_vehLocked, VEH_CFG[g_vehCfg][0], vehFresh(), g_vehSrc, g_vehSpeed, g_vehBlink, g_vehSpeedFrames, g_vehAck,
    outSpeed(), outBlink(), g_testSpeed, g_testBlink, g_disp[0], g_disp[1], g_rx1, g_tx1, millis() / 1000);
}

static void handleLine(String l) {
  l.trim(); if (!l.length()) return;
  char c = toupper(l[0]); String a = l.substring(1); a.trim();
  uint32_t until = millis() + TEST_TIMEOUT_MS;
  switch (c) {
    case '?': break;
    case 'T': g_testSpeed = a.toInt() < 0 ? -1 : constrain(a.toInt(), 0, 255); g_testSpeedUntil = until; break;
    case 'B': g_testBlink = a.equalsIgnoreCase("L") ? 0x02 : a.equalsIgnoreCase("R") ? 0x04 : a == "0" ? 0 : -1; g_testBlinkUntil = until; break;
    case 'D': { int sp = a.indexOf(' '); g_disp[0] = strtoul(a.c_str(), nullptr, 16); g_disp[1] = sp > 0 ? strtoul(a.substring(sp + 1).c_str(), nullptr, 16) : 0;
                g_dispUntil = until; if (!g_disp[0] && !g_disp[1]) g_dispClearUntil = millis() + 1500; break; }
    case 'L': g_log = a.toInt() != 0; break;
    case 'A': g_vehAck = a.toInt() != 0; vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]); break;
    default: Serial.println("{\"error\":\"commands: ? T <kmh> B L|R|0 D <b0> <b1> L 1|0 A 1|0\"}"); return;
  }
  status();
}

void setup() {
  Serial.begin(115200); Serial.setTxTimeoutMs(2);
  g_t0us = micros();
  g_prefs.begin("veh", false);
  twaiStart(true);
  g_vspi = new SPIClass(FSPI); g_vspi->begin(V_SCK, V_MISO, V_MOSI, V_CS); pinMode(V_INT, INPUT_PULLUP);
  g_mcp = new MCP2515(V_CS, 10000000, g_vspi);
  g_vehCfg = g_prefs.getUChar("vcfg", 0) % 6;
  g_vehChip = vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
  g_vehProbeNext = millis() + VEH_PROBE_MS;
}

void loop() {
  static String line; static uint32_t nextBurst = 0, nextDisp = 0;
  rx1();
  vehPoll();
  twai_status_info_t s;
  if (twai_get_status_info(&s) == ESP_OK) { if (s.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery(); else if (s.state == TWAI_STATE_STOPPED) twai_start(); }

  // expire tests
  if (g_testSpeed >= 0 && due(g_testSpeedUntil)) g_testSpeed = -1;
  if (g_testBlink >= 0 && due(g_testBlinkUntil)) g_testBlink = -1;
  if ((g_disp[0] || g_disp[1]) && due(g_dispUntil)) { g_disp[0] = g_disp[1] = 0; g_dispClearUntil = millis() + 1500; }
  bool dispTx = g_disp[0] || g_disp[1] || !due(g_dispClearUntil);

  bool wantMaster = !foreignMaster() && millis() > BOOT_LISTEN_MS;
  bool wantTx = wantMaster || dispTx;
  if (wantTx == g_listen) twaiStart(!wantTx);
  g_master = wantMaster;

  if (g_master && due(nextBurst)) { nextBurst = millis() + ME6_PERIOD_MS; masterBurst(); }
  if (dispTx && due(nextDisp)) { nextDisp = millis() + 100; uint8_t d[8] = {g_disp[0], g_disp[1], 0, 0, 0, 0, 0, 0}; send1(0x1FF, 8, d); }   // only during a display test

  while (Serial.available()) { char ch = Serial.read(); if (ch == '\n' || ch == '\r') { handleLine(line); line = ""; } else if (line.length() < 64) line += ch; }
}
