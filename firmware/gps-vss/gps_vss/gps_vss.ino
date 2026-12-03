/*
 * GPS -> Vehicle Speed Pulse (VSS) for Mobileye 8
 * HW  : Waveshare ESP32-S3-RS485-CAN + GEPRC GEP-M10 (u-blox M10, UART)
 * Core: Arduino-ESP32 3.x
 * Board settings: ESP32S3 Dev Module, USB CDC On Boot = Enabled, Flash 16MB
 *
 * Board pin usage (from Waveshare schematic):
 *   CAN  TX/RX = GPIO15/16, RS485 TX/RX/EN = GPIO17/18/21, RTC I2C SCL/SDA/INT = 38/39/40
 *   GPIO19/20 = USB, GPIO33-37 = internal (flash/PSRAM)
 *
 * Wiring:
 *   J4 (SH1.0 4P): 1=GPIO1  <- GEP-M10 TX
 *                  2=GPIO2  -> GEP-M10 RX
 *                  3=3V3    -> GEP-M10 VCC (spec 3.3-5V)
 *                  4=GND    -> GEP-M10 GND
 *   P1 (2.0mm 2x10): pin 11 = GPIO4 -> 1k -> 2N3904 base (VSS out)
 *                    pin 3  = GND
 *
 * Output: square wave, PULSES_PER_KM pulses per km
 *         5000 pulse/km -> 1.389 Hz per km/h -> 120 km/h = 167 Hz (< ME8/E-box 1 kHz)
 *
 * Serial commands (USB, 115200):
 *   sim <kmh>   force fixed speed output (bench test / ME8 calibration), e.g. "sim 40"
 *   gps         back to GPS mode
 *   stat        print status
 */

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/twai.h>
#include <Preferences.h>

// ---------------- CAN speed output (RAC / 華德 Mobileye profile) ----------------
// From "RAC CAN Message for Moblieye 500K.xlsx":
//   ID 0x0CFF0C22 (29-bit), D0 wiper, D1 R-blink, D2 L-blink, D3 high beam, D4 low beam,
//   D5 brake (00/FF), D6-D7 speed little-endian, 0.01 km/h/bit
#define CAN_TX_PIN      15      // board TWAI TX (to isolated TJA1051)
#define CAN_RX_PIN      16      // board TWAI RX
const uint32_t CAN_SPEED_ID    = 0x0CFF0C22;
const uint32_t CAN_PERIOD_MS   = 50;      // 20 Hz
// bitrate: 250 kbps. Change TWAI_TIMING_CONFIG_250KBITS in canBegin() for 500k.

// ---------------- user config ----------------
#define GPS_RX_PIN      1       // J4 pin1: ESP32 RX <- GEP-M10 TX
#define GPS_TX_PIN      2       // J4 pin2: ESP32 TX -> GEP-M10 RX
#define VSS_OUT_PIN     4       // P1 pin11 -> 1k -> NPN base (collector 4.7k pull-up to 12V -> ME8 orange VSS)

const uint32_t GPS_BAUDS[]     = {115200, 38400, 9600, 230400, 460800, 921600, 57600, 19200};  // GEP-M10 default is 115200; auto-detected
const float    PULSES_PER_KM   = 5000.0f;
const float    MIN_SPEED_KMH   = 1.5f;    // below this -> 0 (GPS jitter when stopped)
const uint32_t MAX_SACC_MMS    = 1500;    // speed accuracy limit (1.5 m/s = 5.4 km/h)
const uint32_t HOLD_MS         = 5000;    // GPS lost: hold last speed this long (tunnel)
const uint32_t RAMP_MS         = 5000;    // then ramp down to 0 over this time
const uint16_t NAV_RATE_MS     = 100;     // 10 Hz (use 200 if unstable)
const uint32_t TICK_HZ         = 20000;   // pulse generator tick (50 us edge resolution)
// ---------------------------------------------

HardwareSerial GPS(1);
hw_timer_t *tickTimer = nullptr;
uint32_t gpsBaud = 0;

// ---------- pulse output: fixed-rate tick + phase accumulator ----------
// Frequency changes never restart the period, so no glitches/stalls at low speed.
volatile uint32_t phaseInc = 0;   // 2^32 * toggles_per_tick
static uint32_t phase = 0;
static bool     level = false;

void ARDUINO_ISR_ATTR onTick() {
  uint32_t inc = phaseInc;
  if (inc == 0) {
    if (level) { level = false; gpio_set_level((gpio_num_t)VSS_OUT_PIN, 0); }
    phase = 0;
    return;
  }
  uint32_t old = phase;
  phase += inc;
  if (phase < old) {               // wrapped -> one edge
    level = !level;
    gpio_set_level((gpio_num_t)VSS_OUT_PIN, level);
  }
}

float outKmh = 0;

void setOutputSpeed(float kmh) {
  if (kmh < MIN_SPEED_KMH) kmh = 0;
  outKmh = kmh;
  float hz = kmh * PULSES_PER_KM / 3600.0f;
  double inc = (double)hz * 2.0 / TICK_HZ * 4294967296.0;   // 2 edges per period
  if (inc > 4294967295.0) inc = 4294967295.0;
  phaseInc = (uint32_t)inc;
}

// ---------- UBX helpers ----------
void ubxSend(uint8_t cls, uint8_t id, const uint8_t *pl, uint16_t len) {
  uint8_t ckA = 0, ckB = 0;
  uint8_t hdr[4] = {cls, id, (uint8_t)(len & 0xFF), (uint8_t)(len >> 8)};
  GPS.write(0xB5); GPS.write(0x62);
  for (int i = 0; i < 4; i++) { GPS.write(hdr[i]); ckA += hdr[i]; ckB += ckA; }
  for (int i = 0; i < len; i++) { GPS.write(pl[i]); ckA += pl[i]; ckB += ckA; }
  GPS.write(ckA); GPS.write(ckB);
}

// UBX-CFG-VALSET, RAM layer only (re-sent every boot, no flash needed)
void valset(uint32_t key, uint32_t val, uint8_t size) {
  uint8_t pl[4 + 4 + 4];
  pl[0] = 0x00; pl[1] = 0x01; pl[2] = 0; pl[3] = 0;   // version, layers=RAM, reserved
  for (int i = 0; i < 4; i++) pl[4 + i] = (key >> (8 * i)) & 0xFF;
  for (int i = 0; i < size; i++) pl[8 + i] = (val >> (8 * i)) & 0xFF;
  ubxSend(0x06, 0x8A, pl, 8 + size);
  GPS.flush();
  delay(50);
}

// Enable GNSS constellations in ONE VALSET (signal config changes restart the GNSS engine;
// u-blox recommends sending them together). GEP-M10 ships with only GPS/QZSS/SBAS active.
void configureSignals() {
  struct KV { uint32_t key; uint8_t val; };
  const KV kv[] = {
    {0x1031001f, 1}, {0x10310001, 1},   // GPS_ENA, GPS_L1CA_ENA
    {0x10310020, 1}, {0x10310005, 1},   // SBAS_ENA, SBAS_L1CA_ENA
    {0x10310021, 1}, {0x10310007, 1},   // GAL_ENA, GAL_E1_ENA
    {0x10310022, 1}, {0x1031000d, 1},   // BDS_ENA, BDS_B1_ENA
    {0x10310024, 1}, {0x10310012, 1},   // QZSS_ENA, QZSS_L1CA_ENA
  };
  uint8_t pl[4 + sizeof(kv) / sizeof(kv[0]) * 5];
  pl[0] = 0x00; pl[1] = 0x01; pl[2] = 0; pl[3] = 0;   // version, RAM layer
  int n = 4;
  for (const KV &e : kv) {
    for (int i = 0; i < 4; i++) pl[n++] = (e.key >> (8 * i)) & 0xFF;
    pl[n++] = e.val;
  }
  ubxSend(0x06, 0x8A, pl, n);
  GPS.flush();
  delay(600);   // GNSS restart after signal change
}

void configureM10() {
  configureSignals();
  valset(0x10740002, 0, 1);            // CFG-UART1OUTPROT-NMEA = off
  valset(0x10740001, 1, 1);            // CFG-UART1OUTPROT-UBX = on
  valset(0x20910007, 1, 1);            // CFG-MSGOUT-UBX_NAV_PVT_UART1 = every epoch
  valset(0x20110021, 4, 1);            // CFG-NAVSPG-DYNMODEL = 4 (automotive)
  valset(0x30210001, NAV_RATE_MS, 2);  // CFG-RATE-MEAS (ms)
}

// Listen at each candidate baud (and both TX/RX orientations) for NMEA ("$G") or UBX (B5 62) sync.
int gpsRxPin = GPS_RX_PIN, gpsTxPin = GPS_TX_PIN;

void gpsOpen(uint32_t b, int rx, int tx) {
  GPS.end();
  GPS.setRxBufferSize(1024);
  GPS.begin(b, SERIAL_8N1, rx, tx);
}

uint32_t detectGpsBaud() {
  for (int swap = 0; swap < 2; swap++) {
    int rx = swap ? GPS_TX_PIN : GPS_RX_PIN;
    int tx = swap ? GPS_RX_PIN : GPS_TX_PIN;
    for (uint32_t b : GPS_BAUDS) {
      gpsOpen(b, rx, tx);
      while (GPS.available()) GPS.read();
      uint32_t t0 = millis();
      uint8_t prev = 0; int hits = 0; uint32_t bytes = 0;
      uint8_t first[24];
      while (millis() - t0 < 1500 && hits < 3) {
        if (!GPS.available()) { delay(1); continue; }
        uint8_t c = GPS.read();
        if (bytes < sizeof(first)) first[bytes] = c;
        bytes++;
        if ((prev == 0xB5 && c == 0x62) || (prev == '$' && c == 'G')) hits++;
        prev = c;
      }
      Serial.printf("  rx=GPIO%d baud %lu: %lu bytes, %d sync |", rx, (unsigned long)b, (unsigned long)bytes, hits);
      for (uint32_t i = 0; i < bytes && i < sizeof(first); i++) Serial.printf(" %02X", first[i]);
      Serial.println();
      if (hits >= 2) { gpsRxPin = rx; gpsTxPin = tx; return b; }
    }
  }
  gpsOpen(GPS_BAUDS[0], GPS_RX_PIN, GPS_TX_PIN);
  return 0;   // not found, staying at default
}

// ---------- UBX parser (NAV-PVT + NAV-SAT + ACK) ----------
uint8_t  buf[8 + 8 + 12 * 80];
uint16_t idx = 0, plLen = 0;

float    gpsKmh = 0, lastValidKmh = 0;
uint32_t lastValidMs = 0;
bool     everValid = false;
uint8_t  lastFixType = 0, lastNumSV = 0;
uint32_t lastSAcc = 0, pvtCount = 0, ackCount = 0, nakCount = 0;
uint8_t  pvtValid = 0, pvtH = 0, pvtM = 0, pvtS = 0;

void handleNavPvt(const uint8_t *p) {
  uint8_t  fixType = p[20];
  bool     fixOK   = p[21] & 0x01;
  uint8_t  numSV   = p[23];
  int32_t  gSpeed  = (int32_t)((uint32_t)p[60] | (uint32_t)p[61] << 8 | (uint32_t)p[62] << 16 | (uint32_t)p[63] << 24); // mm/s
  uint32_t sAcc    = (uint32_t)p[68] | (uint32_t)p[69] << 8 | (uint32_t)p[70] << 16 | (uint32_t)p[71] << 24;            // mm/s
  lastFixType = fixType; lastNumSV = numSV; lastSAcc = sAcc; pvtCount++;
  pvtH = p[8]; pvtM = p[9]; pvtS = p[10]; pvtValid = p[11];

  if (fixOK && fixType >= 3 && sAcc <= MAX_SACC_MMS) {
    float kmh = gSpeed * 0.0036f;
    gpsKmh = (kmh < MIN_SPEED_KMH) ? 0 : kmh;
    lastValidKmh = gpsKmh;
    lastValidMs = millis();
    everValid = true;
  }
}

// NAV-SAT (polled by "sat" command): how many satellites are heard and how strong
void handleNavSat(const uint8_t *p, uint16_t len) {
  uint8_t n = p[5];
  int heard = 0, used = 0, strong = 0, maxCno = 0;
  const char *gn[] = {"GPS", "SBAS", "GAL", "BDS", "IMES", "QZSS", "GLO"};
  int perGnss[7] = {0};
  for (int i = 0; i < n && 8 + 12 * i + 12 <= len; i++) {
    const uint8_t *s = p + 8 + 12 * i;
    uint8_t cno = s[2];
    uint32_t fl = (uint32_t)s[8] | (uint32_t)s[9] << 8;
    if (cno > 0) { heard++; if (s[0] < 7) perGnss[s[0]]++; }
    if (cno >= 30) strong++;
    if (cno > maxCno) maxCno = cno;
    if (fl & 0x08) used++;
  }
  Serial.printf("SAT: listed=%u heard(cno>0)=%d strong(>=30dBHz)=%d used=%d maxCno=%d dBHz |", n, heard, strong, used, maxCno);
  for (int g = 0; g < 7; g++) if (perGnss[g]) Serial.printf(" %s:%d", gn[g], perGnss[g]);
  Serial.println();
}

uint32_t rxBytes = 0;

void pollGps() {
  while (GPS.available()) {
    uint8_t c = GPS.read(); rxBytes++;
    if (idx == 0 && c != 0xB5) continue;
    if (idx == 1 && c != 0x62) { idx = (c == 0xB5) ? 1 : 0; continue; }
    buf[idx++] = c;
    if (idx == 6) {
      plLen = buf[4] | (buf[5] << 8);
      bool isPvt = (buf[2] == 0x01 && buf[3] == 0x07 && plLen == 92);
      bool isAck = (buf[2] == 0x05 && plLen == 2);
      bool isSat = (buf[2] == 0x01 && buf[3] == 0x35 && plLen >= 8 && 8 + plLen <= sizeof(buf));
      if (!isPvt && !isAck && !isSat) { idx = 0; continue; }
    }
    if (idx >= 6 && idx == 6 + plLen + 2) {
      uint8_t ckA = 0, ckB = 0;
      for (int i = 2; i < 6 + plLen; i++) { ckA += buf[i]; ckB += ckA; }
      if (ckA == buf[6 + plLen] && ckB == buf[7 + plLen]) {
        if (buf[2] == 0x01 && buf[3] == 0x07) handleNavPvt(&buf[6]);
        else if (buf[2] == 0x01 && buf[3] == 0x35) handleNavSat(&buf[6], plLen);
        else if (buf[3] == 0x01) ackCount++;
        else nakCount++;
      }
      idx = 0;
    }
    if (idx >= sizeof(buf)) idx = 0;
  }
}

// ---------- speed decision incl. GPS-loss handling ----------
bool  simMode = false;
float simKmh  = 0;

float decideSpeed() {
  if (simMode) return simKmh;
  if (!everValid) return 0;
  uint32_t age = millis() - lastValidMs;
  if (age <= 500) return gpsKmh;                         // fresh
  if (age <= HOLD_MS) return lastValidKmh;               // short outage: hold
  if (age <= HOLD_MS + RAMP_MS)                          // then ramp to 0
    return lastValidKmh * (1.0f - (float)(age - HOLD_MS) / RAMP_MS);
  return 0;
}

// ---------- CAN output ----------
// NO_ACK mode: ME8 may listen silently (no ACK); frames still count as sent.
uint32_t canOk = 0, canErr = 0, canRx = 0, canLastRxId = 0;
bool canUp = false;
uint16_t canKbps = 250;          // saved in NVS, change with "can 250" / "can 500"

void canBegin() {
  if (canUp) { twai_stop(); twai_driver_uninstall(); canUp = false; }
  canOk = canErr = canRx = 0; canLastRxId = 0;
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT((gpio_num_t)CAN_TX_PIN, (gpio_num_t)CAN_RX_PIN, TWAI_MODE_NO_ACK);
  g.tx_queue_len = 4;
  g.rx_queue_len = 8;
  twai_timing_config_t t250 = TWAI_TIMING_CONFIG_250KBITS();
  twai_timing_config_t t500 = TWAI_TIMING_CONFIG_500KBITS();
  twai_timing_config_t t = (canKbps == 500) ? t500 : t250;
  twai_filter_config_t f = TWAI_FILTER_CONFIG_ACCEPT_ALL();
  canUp = (twai_driver_install(&g, &t, &f) == ESP_OK) && (twai_start() == ESP_OK);
}

void canSendSpeed(float kmh) {
  if (!canUp) return;
  twai_status_info_t st;
  if (twai_get_status_info(&st) == ESP_OK) {
    if (st.state == TWAI_STATE_BUS_OFF) { twai_initiate_recovery(); return; }
    if (st.state == TWAI_STATE_STOPPED) { twai_start(); return; }
  }
  twai_message_t m = {};
  m.extd = 1;
  m.identifier = CAN_SPEED_ID;
  m.data_length_code = 8;
  uint32_t v = (uint32_t)(kmh * 100.0f + 0.5f);
  if (v > 0xFFFF) v = 0xFFFF;
  m.data[6] = v & 0xFF;            // D6 low byte
  m.data[7] = (v >> 8) & 0xFF;     // D7 high byte
  // D0-D5 (wiper/blinkers/beams/brake) = 0: not available on this truck
  if (twai_transmit(&m, 0) == ESP_OK) canOk++; else canErr++;
  twai_message_t rx;
  while (twai_receive(&rx, 0) == ESP_OK) { canRx++; canLastRxId = rx.identifier; }   // frames heard on the bus
}

// ---------- serial commands (non-blocking line reader) ----------
void runCommand(String s) {
  s.trim();
  if (s.startsWith("sim")) {
    simKmh = s.substring(3).toFloat(); simMode = true;
    Serial.printf("SIM %.1f km/h -> %.2f Hz\n", simKmh, simKmh * PULSES_PER_KM / 3600);
  } else if (s == "gps") {
    simMode = false; Serial.println("GPS mode");
  } else if (s == "can 250" || s == "can 500") {
    canKbps = (s == "can 500") ? 500 : 250;
    Preferences pr; pr.begin("vss", false); pr.putUShort("canKbps", canKbps); pr.end();
    canBegin();
    Serial.printf("CAN restarted at %uk (saved)\n", canKbps);
  } else if (s == "sat") {
    Serial.printf("PVT time %02u:%02u:%02u UTC valid=0x%02X (bit0 date, bit1 time)\n", pvtH, pvtM, pvtS, pvtValid);
    ubxSend(0x01, 0x35, nullptr, 0);   // poll UBX-NAV-SAT, reply printed when it arrives
  } else if (s == "stat") {
    Serial.printf("mode=%s baud=%lu rxB=%lu pvt=%lu ack=%lu nak=%lu fix=%u sv=%u sAcc=%lu mm/s gps=%.1f out=%.1f km/h (%.2f Hz) age=%ld ms\n",
      simMode ? "SIM" : "GPS", (unsigned long)gpsBaud, (unsigned long)rxBytes, (unsigned long)pvtCount,
      (unsigned long)ackCount, (unsigned long)nakCount, lastFixType, lastNumSV,
      (unsigned long)lastSAcc, gpsKmh, outKmh, outKmh * PULSES_PER_KM / 3600,
      everValid ? (long)(millis() - lastValidMs) : -1L);
    twai_status_info_t st = {};
    if (canUp) twai_get_status_info(&st);
    Serial.printf("CAN %s id=0x%08lX %uk: tx_ok=%lu tx_fail=%lu rx=%lu lastRxId=0x%08lX state=%d txerr=%lu rxerr=%lu busErr=%lu speedRaw=%u\n",
      canUp ? "up" : "DOWN", (unsigned long)CAN_SPEED_ID, canKbps, (unsigned long)canOk, (unsigned long)canErr,
      (unsigned long)canRx, (unsigned long)canLastRxId,
      (int)st.state, (unsigned long)st.tx_error_counter, (unsigned long)st.rx_error_counter, (unsigned long)st.bus_error_count,
      (unsigned)(outKmh * 100.0f + 0.5f));
  } else if (s.length()) {
    Serial.println("cmds: sim <kmh> | gps | stat | sat | can 250 | can 500");
  }
}

void handleSerial() {
  static String line;
  while (Serial.available()) {
    char c = Serial.read();
    if (c == '\n' || c == '\r') { if (line.length()) runCommand(line); line = ""; }
    else if (line.length() < 32) line += c;
  }
}

void setup() {
  Serial.begin(115200);
  uint32_t t0 = millis();
  while (!Serial && millis() - t0 < 1500) delay(10);   // give USB CDC a moment, don't block in car

  pinMode(VSS_OUT_PIN, OUTPUT);
  digitalWrite(VSS_OUT_PIN, LOW);

  tickTimer = timerBegin(1000000);                   // 1 MHz
  timerAttachInterrupt(tickTimer, &onTick);
  timerAlarm(tickTimer, 1000000 / TICK_HZ, true, 0); // 50 us tick

  Serial.println("GPS-VSS: detecting GEP-M10 baud...");
  gpsBaud = detectGpsBaud();
  if (gpsBaud) Serial.printf("GPS found at %lu baud, rx=GPIO%d tx=GPIO%d%s\n", (unsigned long)gpsBaud,
                             gpsRxPin, gpsTxPin, gpsRxPin != GPS_RX_PIN ? " (TX/RX swapped in wiring, handled)" : "");
  else         Serial.println("GPS not detected (check J4 wiring / TX-RX swap). Using 115200.");
  configureM10();
  { Preferences pr; pr.begin("vss", true); canKbps = pr.getUShort("canKbps", 250); pr.end(); }
  canBegin();
  Serial.printf("CAN %s (RAC speed 0x%08lX, %uk, no-ack mode)\n", canUp ? "started" : "FAILED", (unsigned long)CAN_SPEED_ID, canKbps);
  Serial.println("GPS-VSS ready. cmds: sim <kmh> | gps | stat | can 250 | can 500");
}

void loop() {
  pollGps();
  handleSerial();
  static uint32_t t = 0;
  if (millis() - t >= CAN_PERIOD_MS) { t = millis(); setOutputSpeed(decideSpeed()); canSendSpeed(outKmh); }
}
