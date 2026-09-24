/*
 * esp32_canbridge2 - Mobileye master emulator with vehicle-CAN speed input
 * Board : Waveshare ESP32-S3-CAN-2CH
 *   CAN1 = ESP32-S3 native TWAI  (TX GPIO15, RX GPIO16)      -> JB CAN-A (500 kbps): emulate ME6, sniff
 *   CAN2 = XL2515 over SPI (CS 17, INT 18, SCLK 21, MOSI 41, MISO 42) -> vehicle CAN, LISTEN-ONLY
 * Also runs on ESP32-S3-RS485-CAN (same CAN1 pins); CAN2 is simply reported as absent.
 * Build : arduino-cli, FQBN esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default (USB-OTG), lib autowp-mcp2515
 *
 * Vehicle message (RAC-700, "RAC CAN Message for Mobileye 0521.xlsx"):
 *   0x0CFF0C22 ext: D0 wipers, D1 right blink, D2 left blink, D3 high beam, D4 low beam, D5 brake (0/FF)
 *                   D6-D7 speed little-endian x0.01 km/h
 *
 * Serial commands (one per line):
 *   ?            status            V   vehicle-CAN status
 *   L / N        listen-only / normal on CAN1      T 1|0  master burst on/off
 *   S <kmh>      manual speed (used only while no vehicle data);  S -1 clears manual
 *   Y/R/Q <d/s>  fixed gyro values, J 1|0 replay recorded gyro (default 1), G 1|0 gyro-available bit
 *   K <hex>      toggle skip ID ("K *" clears)     B min|all   burst set
 *   E 1|0        echo CAN1 frames  W 1|0  echo vehicle frames (default 0)
 *   D 1|0        save auto-emulate at boot         P <tx> <rx>  re-init CAN1 pins
 *   C <kbps> <mhz>  force vehicle CAN bitrate/crystal (e.g. "C 250 16"); "C auto" re-runs auto-detect
 */
#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>
#include <Preferences.h>
#include "driver/twai.h"
#include "me6_frames.h"

// ---------------- CAN1 (JB CAN-A, TWAI) ----------------
static const int PIN_CANDIDATES[][2] = { {15,16}, {16,15}, {17,18}, {18,17}, {4,5}, {5,4}, {1,2}, {2,1} };
static int g_tx = 15, g_rx = 16;
static bool g_listen = true, g_txBurst = false, g_echo = true, g_minimal = true;
static int  g_manualSpeed = -1;                 // -1 = none
static int16_t g_yawRaw = 0, g_rollRaw = 0, g_pitchRaw = 0;
static bool g_gyroAvail = true, g_gyroReplay = true; static int g_gyroIdx = 0;
static uint16_t g_skip[32]; static int g_nskip = 0;
static uint32_t g_rxCount = 0, g_txCount = 0, g_rxDropped = 0, g_linesDropped = 0, g_t0us = 0;
static Preferences g_prefs; static bool g_autoEmu = false;

// ---------------- CAN2 (vehicle, XL2515) ----------------
#define V_CS 17
#define V_INT 18
#define V_SCK 21
#define V_MOSI 41
#define V_MISO 42
#define VEH_ID 0x0CFF0C22UL
#define VEH_TIMEOUT_MS 500
static SPIClass *g_vspiP = nullptr;   // created in setup(): the MCP2515 ctor calls SPI->begin(), unsafe as a global
static MCP2515 *g_mcpP = nullptr;
#define g_mcp (*g_mcpP)
static bool g_vehPresent = false, g_vehEcho = false, g_vehForced = false;
static int  g_vehKbps = 0, g_vehMhz = 0;
static uint32_t g_vehFrames = 0, g_vehLastMs = 0, g_vehOther = 0;
static uint8_t  g_vehRaw[8] = {0};
static float    g_vehSpeedKmh = 0;

static int16_t degToRaw(float d) { float r = d / -0.00875f; if (r > 32767) r = 32767; if (r < -32768) r = -32768; return (int16_t)r; }

static bool twaiStart(int tx, int rx, bool listen) {
  twai_stop(); twai_driver_uninstall();
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)tx, (gpio_num_t)rx, listen ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
  g.rx_queue_len = 128; g.tx_queue_len = 32;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g, &t, &f) != ESP_OK) return false;
  if (twai_start() != ESP_OK) return false;
  g_tx = tx; g_rx = rx; g_listen = listen; return true;
}

static void probePins() {
  for (auto &p : PIN_CANDIDATES) {
    if (!twaiStart(p[0], p[1], true)) continue;
    uint32_t t = millis(); twai_message_t m;
    while (millis() - t < 400) if (twai_receive(&m, pdMS_TO_TICKS(50)) == ESP_OK) { Serial.printf("# CAN1 pins ok tx=%d rx=%d\n", p[0], p[1]); return; }
  }
  twaiStart(15, 16, true); Serial.println("# CAN1: no traffic heard, using tx=15 rx=16");
}

static void printLine(const char *pre, uint32_t id, int len, const uint8_t *d, int flags) {
  char buf[110]; int n = snprintf(buf, sizeof buf, "%sid = %lX, len = %d, data = ", pre, (unsigned long)id, len);
  for (int i = 0; i < len; i++) n += snprintf(buf + n, sizeof buf - n, "%X ", d[i]);
  n += snprintf(buf + n, sizeof buf - n, ", flags = %d, timestamp = %.3f\n", flags, (micros() - g_t0us) / 1e6f);
  if ((int)Serial.write((const uint8_t*)buf, n) < n) g_linesDropped++;   // OTG CDC: blocks up to the TX timeout, then drops
}

static bool skipped(uint16_t id) { for (int i = 0; i < g_nskip; i++) if (g_skip[i] == id) return true; return false; }

// ---- vehicle CAN ----
static bool vehInit(int kbps, int mhz) {
  CAN_SPEED sp = kbps == 500 ? CAN_500KBPS : kbps == 125 ? CAN_125KBPS : CAN_250KBPS;
  CAN_CLOCK ck = mhz == 8 ? MCP_8MHZ : mhz == 20 ? MCP_20MHZ : MCP_16MHZ;
  if (g_mcp.reset() != MCP2515::ERROR_OK) return false;
  if (g_mcp.setBitrate(sp, ck) != MCP2515::ERROR_OK) return false;
  if (g_mcp.setListenOnlyMode() != MCP2515::ERROR_OK) return false;
  g_vehKbps = kbps; g_vehMhz = mhz; return true;
}
static bool vehAutoDetect() {
  const int kb[] = {250, 500}; const int mz[] = {16, 8, 20};
  for (int m : mz) for (int k : kb) {
    if (!vehInit(k, m)) { Serial.println("# CAN2: XL2515 not responding (board without CAN2?)"); return false; }
    uint32_t t = millis(); struct can_frame f;
    while (millis() - t < 1500) { if (g_mcp.readMessage(&f) == MCP2515::ERROR_OK) { Serial.printf("# CAN2 auto-detect: %d kbps, crystal %d MHz, first id 0x%lX\n", k, m, (unsigned long)(f.can_id & CAN_EFF_MASK)); return true; } delay(2); }
  }
  Serial.println("# CAN2: no vehicle traffic found at 250/500 kbps (8/16/20 MHz); use C <kbps> <mhz>"); return false;
}
static void vehPoll() {
  if (!g_vehPresent) return;
  struct can_frame f;
  while (g_mcp.readMessage(&f) == MCP2515::ERROR_OK) {
    uint32_t id = f.can_id & CAN_EFF_MASK;
    if (g_vehEcho) printLine("V ", id, f.can_dlc, f.data, (f.can_id & CAN_EFF_FLAG) ? 2 : 0);
    if (id == VEH_ID && f.can_dlc >= 8) {
      memcpy(g_vehRaw, f.data, 8); g_vehFrames++; g_vehLastMs = millis();
      g_vehSpeedKmh = (f.data[6] | (f.data[7] << 8)) * 0.01f;
    } else g_vehOther++;
  }
}
static bool vehFresh() { return g_vehPresent && g_vehLastMs && (millis() - g_vehLastMs) < VEH_TIMEOUT_MS; }

// ---- master burst ----
static void sendBurst() {
  bool fresh = vehFresh();
  for (int k = 0; k < ME6_BURST_N; k++) {
    can_frame_t f = me6_burst[k];
    if (g_minimal && f.id != 0x700 && f.id != 0x760 && f.id != 0x703) continue;
    if (skipped(f.id)) continue;
    if (f.id == 0x760) {
      // byte0: bit5 high beam, bit3 wipers, bit2 right, bit1 left, bit0 brake  (ME6/ME8 0x760 layout)
      if (fresh) {
        uint8_t b0 = 0;
        if (g_vehRaw[3]) b0 |= 0x20; if (g_vehRaw[0]) b0 |= 0x08; if (g_vehRaw[1]) b0 |= 0x04; if (g_vehRaw[2]) b0 |= 0x02; if (g_vehRaw[5]) b0 |= 0x01;
        f.data[0] = b0; f.data[1] = 0xAF;
        int s = (int)(g_vehSpeedKmh + 0.5f); f.data[2] = s < 0 ? 0 : s > 255 ? 255 : s;
      } else if (g_manualSpeed >= 0) { f.data[0] = 0; f.data[1] = 0xAF; f.data[2] = g_manualSpeed; }
      else { f.data[0] = 0; f.data[1] = 0xAF; f.data[2] = 0; }   // no source: report 0 km/h (same as ME6 at standstill)
    }
    if (f.id == 0x703) {
      f.data[0] = g_gyroAvail ? 0x80 : 0x00;
      if (g_gyroReplay) { memcpy(&f.data[1], gyro_seq[g_gyroIdx], 6); g_gyroIdx = (g_gyroIdx + 1) % GYRO_SEQ_N; }
      else { f.data[1] = g_yawRaw >> 8; f.data[2] = g_yawRaw; f.data[3] = g_rollRaw >> 8; f.data[4] = g_rollRaw; f.data[5] = g_pitchRaw >> 8; f.data[6] = g_pitchRaw; }
    }
    twai_message_t m = {}; m.identifier = f.id; m.data_length_code = f.len; memcpy(m.data, f.data, 8);
    if (twai_transmit(&m, pdMS_TO_TICKS(5)) == ESP_OK) { g_txCount++; if (g_echo) printLine("", m.identifier, m.data_length_code, m.data, 1); }
  }
}

static void status() {
  twai_status_info_t s; twai_get_status_info(&s);
  Serial.printf("# auto=%d gyro=%s mode=%s burst=%s(%s) pins tx=%d rx=%d manualSpeed=%d vehSpeed=%.1f(%s) rx=%lu tx=%lu drop=%lu usbDrop=%lu busErr=%lu state=%d skips:",
    g_autoEmu, g_gyroReplay ? "replay" : "fixed", g_listen ? "LISTEN" : "NORMAL", g_txBurst ? "ON" : "OFF", g_minimal ? "min" : "all",
    g_tx, g_rx, g_manualSpeed, g_vehSpeedKmh, vehFresh() ? "fresh" : "stale", g_rxCount, g_txCount, g_rxDropped, g_linesDropped, s.bus_error_count, (int)s.state);
  for (int i = 0; i < g_nskip; i++) Serial.printf(" %X", g_skip[i]);
  Serial.println();
}
static void vehStatus() {
  Serial.printf("# CAN2 present=%d %dkbps/%dMHz frames(0x%lX)=%lu other=%lu age=%lums speed=%.2f km/h raw=", g_vehPresent, g_vehKbps, g_vehMhz,
    (unsigned long)VEH_ID, g_vehFrames, g_vehOther, g_vehLastMs ? millis() - g_vehLastMs : 0, g_vehSpeedKmh);
  for (int i = 0; i < 8; i++) Serial.printf("%02X ", g_vehRaw[i]);
  Serial.printf(" wip=%d R=%d L=%d HB=%d LB=%d brk=%d\n", !!g_vehRaw[0], !!g_vehRaw[1], !!g_vehRaw[2], !!g_vehRaw[3], !!g_vehRaw[4], !!g_vehRaw[5]);
}

static void handleLine(String l) {
  l.trim(); if (!l.length()) return;
  char c = toupper(l[0]); String a = l.substring(1); a.trim();
  switch (c) {
    case '?': status(); break;
    case 'V': vehStatus(); break;
    case 'L': g_txBurst = false; twaiStart(g_tx, g_rx, true); Serial.println("# CAN1 listen-only"); break;
    case 'N': twaiStart(g_tx, g_rx, false); Serial.println("# CAN1 normal (TX enabled)"); break;
    case 'T': g_txBurst = a.toInt() != 0; if (g_txBurst && g_listen) Serial.println("# WARNING: CAN1 still listen-only, send N first"); status(); break;
    case 'S': g_manualSpeed = a.toInt() < 0 ? -1 : constrain(a.toInt(), 0, 255); status(); break;
    case 'Y': g_yawRaw = degToRaw(a.toFloat()); g_gyroReplay = false; status(); break;
    case 'R': g_rollRaw = degToRaw(a.toFloat()); break;
    case 'Q': g_pitchRaw = degToRaw(a.toFloat()); break;
    case 'G': g_gyroAvail = a.toInt() != 0; break;
    case 'J': g_gyroReplay = a.toInt() != 0; status(); break;
    case 'E': g_echo = a.toInt() != 0; break;
    case 'W': g_vehEcho = a.toInt() != 0; break;
    case 'B': g_minimal = !a.equalsIgnoreCase("all"); status(); break;
    case 'K': { if (a == "*") { g_nskip = 0; break; } uint16_t id = strtoul(a.c_str(), nullptr, 16);
      for (int i = 0; i < g_nskip; i++) if (g_skip[i] == id) { g_skip[i] = g_skip[--g_nskip]; status(); return; }
      if (g_nskip < 32) g_skip[g_nskip++] = id; status(); break; }
    case 'D': g_autoEmu = a.toInt() != 0; g_prefs.putBool("auto", g_autoEmu); Serial.printf("# auto-emulate at boot = %d (saved)\n", g_autoEmu); break;
    case 'P': { int tx = a.toInt(); int sp = a.indexOf(' '); int rx = sp > 0 ? a.substring(sp + 1).toInt() : g_rx;
      Serial.printf("# CAN1 reinit tx=%d rx=%d -> %s\n", tx, rx, twaiStart(tx, rx, g_listen) ? "ok" : "FAIL"); break; }
    case 'C': { if (a.equalsIgnoreCase("auto")) { g_vehForced = false; g_vehPresent = vehAutoDetect(); break; }
      int kb = a.toInt(); int sp = a.indexOf(' '); int mz = sp > 0 ? a.substring(sp + 1).toInt() : 16;
      g_vehPresent = vehInit(kb, mz); g_vehForced = true; Serial.printf("# CAN2 forced %d kbps / %d MHz -> %s\n", kb, mz, g_vehPresent ? "ok" : "FAIL"); break; }
    default: Serial.println("# ? V L N T S Y R Q G J K B E W D P C");
  }
}

void setup() {
  Serial.begin(115200); Serial.setTxTimeoutMs(2);
  uint32_t t = millis(); while (!Serial && millis() - t < 3000) {}
  g_t0us = micros();
  Serial.println("# esp32_canbridge2 boot");
  g_prefs.begin("canbridge", false); g_autoEmu = g_prefs.getBool("auto", false);
  probePins();
  if (g_autoEmu) { g_gyroReplay = true; g_echo = false; twaiStart(g_tx, g_rx, false); g_txBurst = true; Serial.println("# auto-emulate: CAN1 NORMAL, minimal burst ON"); }
  pinMode(V_INT, INPUT_PULLUP);
  g_vspiP = new SPIClass(FSPI); g_vspiP->begin(V_SCK, V_MISO, V_MOSI, V_CS);
  g_mcpP = new MCP2515(V_CS, 10000000, g_vspiP);
  g_vehPresent = vehAutoDetect();
  status(); vehStatus();
}

void loop() {
  static String line; static uint32_t nextBurst = 0;
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) { g_rxCount++; if (g_echo) printLine("", m.identifier, m.data_length_code, m.data, 0); }
  twai_status_info_t s; if (twai_get_status_info(&s) == ESP_OK) {
    g_rxDropped = s.rx_missed_count + s.rx_overrun_count;
    if (s.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery(); else if (s.state == TWAI_STATE_STOPPED) twai_start();
  }
  vehPoll();
  if (g_txBurst && !g_listen && (int32_t)(millis() - nextBurst) >= 0) { nextBurst = millis() + ME6_PERIOD_MS; sendBurst(); }
  while (Serial.available()) { char ch = Serial.read(); if (ch == '\n' || ch == '\r') { handleLine(line); line = ""; } else if (line.length() < 64) line += ch; }
}
