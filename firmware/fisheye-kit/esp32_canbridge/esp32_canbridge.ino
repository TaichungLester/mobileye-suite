/*
 * esp32_canbridge - Mobileye CAN-A sniffer + ME6 master emulator
 * Board : Waveshare ESP32-S3-RS485-CAN (ESP32-S3, native TWAI)
 * Build : arduino-cli, FQBN esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default  (USB-OTG/TinyUSB; the hwcdc USB-Serial-JTAG mode stopped answering the host)
 *
 * Boots in LISTEN-ONLY mode (never ACKs, never transmits) and streams every
 * frame over USB in the same text format as ME6MOIS.log:
 *   id = 760, len = 8, data = 0 AF 0 0 0 0 0 9 , flags = 0, timestamp = 12.345
 *
 * Serial commands (one per line):
 *   ?            status
 *   L            listen-only mode (default)
 *   N            normal mode (TX enabled, still logs RX)
 *   T 1 / T 0    start / stop the 74 ms master burst (needs N mode)
 *   S <kmh>      vehicle speed for 0x760 byte2
 *   Y <deg/s>    yaw rate for 0x703 (raw = deg/s / -0.00875)
 *   R <deg/s>    roll rate, Q <deg/s> pitch rate (0x703 bytes 3-6)
 *   G 1 / G 0    0x703 gyro-available bit (default 1)
 *   J 1 / J 0    replay the recorded real-ME6 0x703 sequence instead of fixed Y/R/Q values (default 1)
 *   K <hex>      toggle skip for an ID, e.g. "K 727"; "K *" clears all skips
 *   B min        burst = only 0x700 0x760 0x703
 *   B all        burst = full ME6 table (default)
 *   E 1 / E 0    echo RX frames to serial (default 1)
 *   P <tx> <rx>  re-init TWAI on other GPIOs (if auto-probe picked wrong pins)
 *   D 1 / D 0    save "auto-emulate at boot" (NORMAL + minimal burst + gyro replay, no PC needed)
 */
#include <Arduino.h>
#include "driver/twai.h"
#include <Preferences.h>
#include "me6_frames.h"

// ---- pins: auto-probed at boot from this list (first pair that hears traffic) ----
static const int PIN_CANDIDATES[][2] = { {15,16}, {16,15}, {17,18}, {18,17}, {4,5}, {5,4}, {1,2}, {2,1}, {6,7}, {7,6}, {21,20}, {20,21}, {47,48}, {48,47} };
static int g_tx = 15, g_rx = 16;

static bool   g_listen   = true;
static bool   g_txBurst  = false;
static bool   g_echo     = true;
static bool   g_minimal  = false;
static uint8_t g_speed   = 0;
static int16_t g_yawRaw  = 0, g_rollRaw = 0, g_pitchRaw = 0;
static bool   g_gyroAvail = true;
static bool   g_gyroReplay = true; static int g_gyroIdx = 0;
static uint16_t g_skip[32]; static int g_nskip = 0;
static uint32_t g_rxCount = 0, g_txCount = 0, g_rxDropped = 0;
static uint32_t g_t0us = 0;
static Preferences g_prefs; static bool g_autoEmu = false;

static int16_t degToRaw(float d) { float r = d / -0.00875f; if (r > 32767) r = 32767; if (r < -32768) r = -32768; return (int16_t)r; }

static bool twaiStart(int tx, int rx, bool listen) {
  twai_stop(); twai_driver_uninstall();
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)tx, (gpio_num_t)rx, listen ? TWAI_MODE_LISTEN_ONLY : TWAI_MODE_NORMAL);
  g.rx_queue_len = 128; g.tx_queue_len = 32;
  twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  if (twai_driver_install(&g, &t, &f) != ESP_OK) return false;
  if (twai_start() != ESP_OK) return false;
  g_tx = tx; g_rx = rx; g_listen = listen;
  return true;
}

static void probePins() {
  for (auto &p : PIN_CANDIDATES) {
    if (!twaiStart(p[0], p[1], true)) continue;
    uint32_t t = millis(); twai_message_t m;
    while (millis() - t < 400) {
      if (twai_receive(&m, pdMS_TO_TICKS(50)) == ESP_OK) { Serial.printf("# pins ok tx=%d rx=%d\n", p[0], p[1]); return; }
    }
  }
  twaiStart(15, 16, true);
  Serial.println("# no traffic heard on any candidate pins, using tx=15 rx=16 (use P <tx> <rx>)");
}

static uint32_t g_linesDropped = 0;
static void printFrame(const twai_message_t &m, bool tx) {
  // build the whole line first and only write it if it fits, so lines never get truncated or merged
  char buf[96]; int n = snprintf(buf, sizeof buf, "id = %X, len = %d, data = ", m.identifier, m.data_length_code);
  for (int i = 0; i < m.data_length_code; i++) n += snprintf(buf + n, sizeof buf - n, "%X ", m.data[i]);
  n += snprintf(buf + n, sizeof buf - n, ", flags = %d, timestamp = %.3f\n", tx ? 1 : 0, (micros() - g_t0us) / 1e6f);
  if ((int)Serial.write((const uint8_t*)buf, n) < n) g_linesDropped++;   // OTG CDC: blocks up to the TX timeout, then drops
}

static bool skipped(uint16_t id) { for (int i = 0; i < g_nskip; i++) if (g_skip[i] == id) return true; return false; }

static void sendBurst() {
  for (int k = 0; k < ME6_BURST_N; k++) {
    can_frame_t f = me6_burst[k];
    if (g_minimal && f.id != 0x700 && f.id != 0x760 && f.id != 0x703) continue;
    if (skipped(f.id)) continue;
    if (f.id == 0x760) f.data[2] = g_speed;
    if (f.id == 0x703) {
      f.data[0] = g_gyroAvail ? 0x80 : 0x00;
      if (g_gyroReplay) { memcpy(&f.data[1], gyro_seq[g_gyroIdx], 6); g_gyroIdx = (g_gyroIdx + 1) % GYRO_SEQ_N; }
      else {
        f.data[1] = (uint8_t)(g_yawRaw >> 8);   f.data[2] = (uint8_t)g_yawRaw;
        f.data[3] = (uint8_t)(g_rollRaw >> 8);  f.data[4] = (uint8_t)g_rollRaw;
        f.data[5] = (uint8_t)(g_pitchRaw >> 8); f.data[6] = (uint8_t)g_pitchRaw;
      }
    }
    twai_message_t m = {}; m.identifier = f.id; m.data_length_code = f.len; memcpy(m.data, f.data, 8);
    if (twai_transmit(&m, pdMS_TO_TICKS(5)) == ESP_OK) { g_txCount++; if (g_echo) printFrame(m, true); }
  }
}

static void status() {
  twai_status_info_t s; twai_get_status_info(&s);
  Serial.printf("# auto=%d gyro=%s ", g_autoEmu, g_gyroReplay ? "replay" : "fixed");
  Serial.printf("mode=%s burst=%s(%s) pins tx=%d rx=%d speed=%u yaw=%.2f rx=%lu tx=%lu drop=%lu usbDrop=%lu busErr=%lu state=%d skips:",
    g_listen ? "LISTEN" : "NORMAL", g_txBurst ? "ON" : "OFF", g_minimal ? "min" : "all", g_tx, g_rx, g_speed,
    g_yawRaw * -0.00875f, g_rxCount, g_txCount, g_rxDropped, g_linesDropped, s.bus_error_count, (int)s.state);
  for (int i = 0; i < g_nskip; i++) Serial.printf(" %X", g_skip[i]);
  Serial.println();
}

static void handleLine(String l) {
  l.trim(); if (!l.length()) return;
  char c = toupper(l[0]); String a = l.substring(1); a.trim();
  switch (c) {
    case '?': status(); break;
    case 'L': g_txBurst = false; twaiStart(g_tx, g_rx, true);  Serial.println("# listen-only"); break;
    case 'N': twaiStart(g_tx, g_rx, false); Serial.println("# normal mode (TX enabled)"); break;
    case 'T': g_txBurst = a.toInt() != 0; if (g_txBurst && g_listen) Serial.println("# WARNING: still in listen-only, send N first"); status(); break;
    case 'S': g_speed = constrain(a.toInt(), 0, 255); status(); break;
    case 'Y': g_yawRaw = degToRaw(a.toFloat()); g_gyroReplay = false; status(); break;
    case 'R': g_rollRaw = degToRaw(a.toFloat()); break;
    case 'Q': g_pitchRaw = degToRaw(a.toFloat()); break;
    case 'G': g_gyroAvail = a.toInt() != 0; break;
    case 'J': g_gyroReplay = a.toInt() != 0; status(); break;
    case 'E': g_echo = a.toInt() != 0; break;
    case 'B': g_minimal = a.equalsIgnoreCase("min"); status(); break;
    case 'K': {
      if (a == "*") { g_nskip = 0; break; }
      uint16_t id = strtoul(a.c_str(), nullptr, 16);
      for (int i = 0; i < g_nskip; i++) if (g_skip[i] == id) { g_skip[i] = g_skip[--g_nskip]; status(); return; }
      if (g_nskip < 32) g_skip[g_nskip++] = id; status(); break; }
    case 'D': g_autoEmu = a.toInt() != 0; g_prefs.putBool("auto", g_autoEmu); Serial.printf("# auto-emulate at boot = %d (saved)\n", g_autoEmu); break;
    case 'P': { int tx = a.toInt(); int sp = a.indexOf(' '); int rx = sp > 0 ? a.substring(sp + 1).toInt() : g_rx;
      Serial.printf("# reinit tx=%d rx=%d -> %s\n", tx, rx, twaiStart(tx, rx, g_listen) ? "ok" : "FAIL"); break; }
    default: Serial.println("# ? L N T S Y R Q G K B E P");
  }
}

void setup() {
  // (16 KB CDC TX buffer removed: USB CDC stopped responding after the host closed the port)
  Serial.begin(115200);
  Serial.setTxTimeoutMs(2);   // never block on USB CDC when no host is reading
  uint32_t t = millis(); while (!Serial && millis() - t < 3000) {}
  g_t0us = micros();
  Serial.println("# esp32_canbridge boot, probing CAN pins (listen-only)...");
  g_prefs.begin("canbridge", false); g_autoEmu = g_prefs.getBool("auto", false);
  probePins();
  if (g_autoEmu) { g_minimal = true; g_gyroReplay = true; g_echo = false; twaiStart(g_tx, g_rx, false); g_txBurst = true; Serial.println("# auto-emulate: NORMAL, minimal burst ON"); }
  status();
}

void loop() {
  static String line; static uint32_t nextBurst = 0;
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) { g_rxCount++; if (g_echo) printFrame(m, false); }
  twai_status_info_t s; if (twai_get_status_info(&s) == ESP_OK) {
    g_rxDropped = s.rx_missed_count + s.rx_overrun_count;
    if (s.state == TWAI_STATE_BUS_OFF) { twai_initiate_recovery(); }
    else if (s.state == TWAI_STATE_STOPPED) { twai_start(); }
  }
  if (g_txBurst && !g_listen && (int32_t)(millis() - nextBurst) >= 0) { nextBurst = millis() + ME6_PERIOD_MS; sendBurst(); }
  while (Serial.available()) { char ch = Serial.read(); if (ch == '\n' || ch == '\r') { handleLine(line); line = ""; } else if (line.length() < 64) line += ch; }
}
