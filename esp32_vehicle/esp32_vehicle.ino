/*
 * esp32_vehicle - production firmware: Mobileye Fisheye side units without ME6/ME8
 * Board : Waveshare ESP32-S3-CAN-2CH
 *   CAN1 = TWAI (TX GPIO15 / RX GPIO16) -> JB CAN-A, 500 kbps. CAN1 120R jumper ON (the JB has no termination).
 *   CAN2 = XL2515 (CS17 INT18 SCK21 MOSI41 MISO42) -> vehicle CAN, LISTEN-ONLY (never ACKs, never transmits).
 * Build : arduino-cli, FQBN esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default, lib autowp-mcp2515
 *
 * Behaviour
 *  - Acts as master (0x700 + 0x760 + 0x703 every 74 ms) unless a real master is sending 0x760 (then it sends
 *    nothing; takes over again 1 s after the real master disappears). CAN1 always runs in normal mode, so the
 *    board ACKs frames even while it sends nothing: an ME8 alone on a bench bus with the board no longer gets
 *    stuck resending its first 0x760 (2026-10-31). CAN1 is fixed at 500 kbps like the JB, so this is safe.
 *  - The JB latches the unit mask of the FIRST 0x760 it sees, and the kit, JB and side units power up together.
 *    So the camera set is saved in NVS (learned at installation) and the first 0x760 is held back until every
 *    saved unit is transmitting (max 20 s, then the saved mask is declared anyway so the JB flags the missing unit).
 *    No saved set yet: listen 8 s, then declare what was heard and save it. "M 0" forgets the set, "M <hex>" sets it
 *    and declares it immediately (power-cycle the JB afterwards so it latches the new set).
 *  - 0x760 byte7 unit mask = saved set | every side unit heard since boot (0x610..0x650), never shrinks.
 *  - Vehicle speed + left/right blinkers from CAN2: RAC-700 0x0CFF0C22 (D6-D7 LE x0.01 km/h, D1 right, D2 left),
 *    J1939 CCVS PGN 65265 (D1-D2 /256), J1939 WSI PGN 65215 (D0-D1 /256, only if nothing better).
 *    Bitrate 250/500 k + crystal 8/16/20 MHz auto-detected, remembered. A config is only accepted once a known
 *    speed message decodes (at a wrong bitrate the XL2515 delivers garbage frames); 5 s without speed -> re-probe.
 *    "C <kbps> <mhz>" forces a config (saved), "C auto" returns to auto-detect.
 *    Once the speed message is known, the XL2515 hardware filters pass only that message (a passenger-car bus
 *    carries ~1800 frames/s; with 2 RX buffers the speed frame was occasionally lost -> momentary 0 km/h).
 *  - Vehicle speed older than 500 ms -> 0 km/h is sent (never a stale or default speed).
 *  - Gyro: LSM6DSO on the SH1.0 port (I2C 100 kHz, IO1/IO2 in either order, 0x6A/0x6B), 104 Hz, +-250 dps (8.75 mdps/LSB = the
 *    Mobileye 0x703 scale). Any mounting orientation: while still (vehicle speed 0, or no vehicle data and a quiet
 *    gyro) the accelerometer gives "up" and the gyro bias is re-zeroed; yaw = (gyro - bias) . up, positive = left.
 *    Output like the ME8 (measured 2026-10-16): 0x703 bytes 1-2 = -yaw/0.00875 (roll 3-4, pitch 5-6 likewise),
 *    0x760 byte1 = 0xEF (gyro available), 0x760 bytes 5-6 = +yaw/0.00875.
 *    Vehicle speed known and < 0.5 km/h: yaw, roll and pitch are sent as 0 ("still":1 in the status), like the ME8.
 *    No IMU, or not calibrated yet: 0x703 replays the recorded ME6 sequence and 0x760 says gyro not available.
 *    "Z" forces a re-zero now (only do it while the vehicle is standing still). "I" scans the I2C bus.
 *    Not found at boot -> retried every 5 s (hot-plug); SDA/SCL tried in both orders; LSM6DS3/DSL accepted too.
 *
 * USB serial (115200) test interface, one command per line; every test expires after 120 s:
 *   ?          one-line JSON status
 *   T <kmh>    test speed override (T -1 = off)
 *   B L|R|0    test blinker override
 *   D <b0> <b1> side-display test via 0x1FF (hex, e.g. "D 40 00" = red pedestrian on Port A; "D 0 0" = off)
 *   L 1|0      log all CAN frames (CAN1 as "id = ...", CAN2 prefixed "V ")
 *   A 1|0      CAN2 bench ACK mode (only with a lone USB-CAN tool on CAN2; not saved)
 *   P <id> <byte> <BE|LE> <scale> [X]   custom speed message, saved (X = 29-bit ID). Example Ford Kuga:
 *              "P 202 6 BE 0.01" (0x202 bytes 6-7 big-endian x0.01 km/h). "P 0" = off. Checked before the built-ins.
 * 0x1FF bits (byte0 = Port A left, byte1 = Port B right): 02 yellow vehicle, 04 yellow pedestrian,
 *   08 red vehicle, 20 eye, 40 red pedestrian, 80 ER.
 */
#include <Arduino.h>
#include <SPI.h>
#include <mcp2515.h>
#include <Preferences.h>
#include <Wire.h>
#include "driver/twai.h"
#include "me6_frames.h"

#define FW_VERSION "1.2.2"
#define PIN_TX 15
#define PIN_RX 16
#define V_CS 17
#define V_INT 18
#define V_SCK 21
#define V_MOSI 41
#define V_MISO 42
#define READY_MAX_MS 20000          // saved units not all present by then -> start anyway
#define FIRST_INSTALL_LISTEN_MS 8000 // no saved set: learn for this long before the first 0x760
#define FOREIGN_MASTER_TIMEOUT_MS 1000
#define VEH_TIMEOUT_MS 500
#define VEH_PROBE_MS 1500
#define TEST_TIMEOUT_MS 120000UL
#define IMU_SDA 1
#define IMU_SCL 2
#define GYRO_DPS_PER_LSB 0.00875f   // LSM6DSO +-250 dps; identical to the Mobileye 0x703 scale
#define ACC_G_PER_LSB 0.000061f     // +-2 g
#define CAL_WINDOW_MS 1000

static Preferences g_prefs;

// ---- CAN1 / master ----
static bool     g_listen = true, g_master = false, g_log = false;
static uint32_t g_lastForeign760 = 0, g_last123 = 0, g_rx1 = 0, g_tx1 = 0, g_t0us = 0;
static uint8_t  g_foreignMask = 0x01, g_stickyMask = 0x01, g_jb123[8] = {0};
static uint8_t  g_savedMask = 0;                 // camera set learned at installation (NVS "mask"), 0 = none yet
static bool     g_ready = false;                 // first 0x760 allowed
static uint32_t g_slotSeen[6] = {0};
static uint32_t g_slotSince[6] = {0};            // start of the current continuous presence of each slot
// ME6/ME8 send their own 0x650 (FOE) / 0x640 messages, which look like side-unit slots 5/4. On the RAC-700 install
// an ME8 briefly on the bus got slot 5 saved into the camera set -> JB waited for a missing unit -> ER.
#define SLOT_IGNORE_AFTER_MASTER_MS 3000
#define SLOT_STABLE_MS 10000             // a unit must be present this long before it is added to the saved set
static int      g_gyroIdx = 0;

// ---- CAN2 / vehicle ----
static SPIClass *g_vspi = nullptr;
static MCP2515  *g_mcp = nullptr;
static bool     g_vehChip = false, g_vehLocked = false, g_vehAck = false, g_vehForced = false, g_vehFiltered = false;
static int      g_vehCfg = 0;
static const int VEH_CFG[][2] = { {250, 16}, {500, 16}, {250, 8}, {500, 8}, {250, 20}, {500, 20} };
static uint32_t g_vehProbeNext = 0, g_vehLastMs = 0, g_vehFrames = 0, g_vehSpeedFrames = 0;
static float    g_vehSpeed = 0;
static uint8_t  g_vehBlink = 0;                  // 0x760 byte0 bits: 0x04 right, 0x02 left
static char     g_vehSrc[20] = "";
// custom speed message (saved): id, 29-bit?, first byte, big-endian?, scale
static bool     g_pEn = false, g_pExt = false, g_pBE = true;
static uint32_t g_pId = 0; static uint8_t g_pByte = 0; static float g_pScale = 0.01f;

// ---- IMU (LSM6DSO) ----
static bool     g_imu = false, g_imuCal = false;
static uint8_t  g_imuAddr = 0, g_imuWho = 0, g_imuSda = IMU_SDA, g_imuScl = IMU_SCL;
static uint32_t g_imuRetry = 0;
static uint32_t g_imuNext = 0, g_imuErr = 0, g_imuCalCount = 0, g_imuLastCal = 0;
static float    g_bias[3] = {0, 0, 0};           // gyro bias, LSB
static float    g_up[3] = {0, 0, 1}, g_e1[3] = {1, 0, 0}, g_e2[3] = {0, 1, 0};   // up + horizontal basis (sensor frame)
static float    g_yaw = 0, g_roll = 0, g_pitch = 0;   // deg/s, averaged over the last burst interval
static double   g_accY = 0, g_accR = 0, g_accP = 0; static int g_accN = 0;
// stillness window
static double   g_wG[3], g_wG2[3], g_wA[3]; static int g_wN = 0; static uint32_t g_wStart = 0;
static bool     g_forceCal = false;
static bool     g_watch = false;                 // "W 1": never act as master (RAM only)
static bool     g_yStream = false;              // "Y 1": print "y <ms> <yaw> <roll> <pitch> <cal> <upx> <upy> <upz>" every 74 ms (deg/s, left +)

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
  g_vehFiltered = false;                                // reset() leaves the masks at 0 = accept everything
  if (g_mcp->reset() != MCP2515::ERROR_OK || g_mcp->setBitrate(sp, ck) != MCP2515::ERROR_OK) return false;
  return (g_vehAck ? g_mcp->setNormalMode() : g_mcp->setListenOnlyMode()) == MCP2515::ERROR_OK;
}

// pass only the speed message we decode (both RX buffers get the same mask/filter)
static void vehApplyFilter() {
  bool ext; uint32_t mask, id;
  if (!strcmp(g_vehSrc, "CUSTOM"))    { ext = g_pExt; id = g_pId; mask = ext ? 0x1FFFFFFF : 0x7FF; }
  else if (!strcmp(g_vehSrc, "RAC"))  { ext = true; id = 0x0CFF0C22; mask = 0x1FFFFFFF; }
  else if (!strcmp(g_vehSrc, "CCVS")) { ext = true; id = 0x00FEF100; mask = 0x00FFFF00; }   // any priority / source address
  else if (!strcmp(g_vehSrc, "WSI"))  { ext = true; id = 0x00FEBF00; mask = 0x00FFFF00; }
  else return;
  bool ok = g_mcp->setFilterMask(MCP2515::MASK0, ext, mask) == MCP2515::ERROR_OK
         && g_mcp->setFilterMask(MCP2515::MASK1, ext, mask) == MCP2515::ERROR_OK;
  const MCP2515::RXF rxf[6] = {MCP2515::RXF0, MCP2515::RXF1, MCP2515::RXF2, MCP2515::RXF3, MCP2515::RXF4, MCP2515::RXF5};
  for (int i = 0; i < 6 && ok; i++) ok = g_mcp->setFilter(rxf[i], ext, id) == MCP2515::ERROR_OK;
  ok = ok && (g_vehAck ? g_mcp->setNormalMode() : g_mcp->setListenOnlyMode()) == MCP2515::ERROR_OK;
  if (!ok) vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);   // fall back to accept-all
  g_vehFiltered = ok;
}

static void vehPoll() {
  if (!g_vehChip) return;
  // locked config lost its speed message for 5 s (wrong saved config / other vehicle) -> probe again
  if (g_vehLocked && !g_vehForced && g_vehLastMs && millis() - g_vehLastMs > 5000) { g_vehLocked = false; g_vehProbeNext = millis(); }
  if (!g_vehLocked && due(g_vehProbeNext)) {           // background auto-detect
    g_vehCfg = (g_vehCfg + 1) % 6; g_vehProbeNext = millis() + VEH_PROBE_MS;
    vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
  }
  uint32_t speedBefore = g_vehSpeedFrames;
  struct can_frame f;
  for (int n = 0; n < 16; n++) {
    uint8_t ints = g_mcp->getInterrupts();               // XL2515: read CANINTF, not the READ STATUS shortcut
    MCP2515::RXBn rxb;
    if (ints & MCP2515::CANINTF_RX0IF) rxb = MCP2515::RXB0; else if (ints & MCP2515::CANINTF_RX1IF) rxb = MCP2515::RXB1; else break;
    bool ok = g_mcp->readMessage(rxb, &f) == MCP2515::ERROR_OK;
    if (g_mcp->getInterrupts() & (rxb == MCP2515::RXB0 ? MCP2515::CANINTF_RX0IF : MCP2515::CANINTF_RX1IF)) g_mcp->clearInterrupts();
    if (!ok) continue;
    g_vehFrames++;
    bool ext = f.can_id & CAN_EFF_FLAG; uint32_t id = f.can_id & (ext ? CAN_EFF_MASK : CAN_SFF_MASK);
    logFrame("V ", id, f.can_dlc, f.data, ext ? 2 : 0);
    if (g_pEn && id == g_pId && ext == g_pExt && f.can_dlc >= g_pByte + 2) {         // custom profile
      uint16_t raw = g_pBE ? (f.data[g_pByte] << 8 | f.data[g_pByte + 1]) : (f.data[g_pByte + 1] << 8 | f.data[g_pByte]);
      g_vehSpeed = raw * g_pScale; g_vehBlink = 0; g_vehLastMs = millis(); g_vehSpeedFrames++; strcpy(g_vehSrc, "CUSTOM");
      continue;
    }
    if (!ext) continue;
    if (g_pEn && vehFresh() && !strcmp(g_vehSrc, "CUSTOM")) continue;               // custom profile wins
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
  if (!g_vehLocked && g_vehSpeedFrames != speedBefore) { g_vehLocked = true; g_prefs.putUChar("vcfg", g_vehCfg); }
  if (g_vehLocked && !g_vehFiltered && g_vehSpeedFrames != speedBefore) vehApplyFilter();
}

static uint8_t outSpeed() {
  if (g_testSpeed >= 0) return g_testSpeed;
  if (!vehFresh()) return 0;                            // no stale / default speed on a vehicle
  int v = (int)(g_vehSpeed + 0.5f); return v < 0 ? 0 : v > 255 ? 255 : v;
}
static uint8_t outBlink() { if (g_testBlink >= 0) return g_testBlink; return vehFresh() ? g_vehBlink : 0; }

// ---------------- IMU ----------------
static bool imuWrite(uint8_t reg, uint8_t v) { Wire.beginTransmission(g_imuAddr); Wire.write(reg); Wire.write(v); return Wire.endTransmission() == 0; }
static bool imuReadN(uint8_t reg, uint8_t *buf, int n) {
  // write the register address WITH a stop, then read: a failed repeated-start (endTransmission(false)) leaves the
  // arduino-esp32 I2C driver locked, so probing the wrong SDA/SCL order first broke every later access (v1.1.0-1.1.2)
  Wire.beginTransmission(g_imuAddr); Wire.write(reg);
  if (Wire.endTransmission(true) != 0) return false;
  if (Wire.requestFrom((int)g_imuAddr, n) != n) return false;
  for (int i = 0; i < n; i++) buf[i] = Wire.read();
  return true;
}
static void normalize(float *v) { float m = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]); if (m > 1e-6f) { v[0] /= m; v[1] /= m; v[2] /= m; } }
static void cross(const float *a, const float *b, float *o) { o[0] = a[1] * b[2] - a[2] * b[1]; o[1] = a[2] * b[0] - a[0] * b[2]; o[2] = a[0] * b[1] - a[1] * b[0]; }
static float dot3(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

static bool imuWhoOk(uint8_t w) { return w == 0x6C || w == 0x6A || w == 0x69; }   // LSM6DSO/DSOX, LSM6DSL, LSM6DS3: same registers used here

static bool g_imuDbg = false;
// probing the wrong SDA/SCL order clocks garbage into the sensor and the first transaction on the right pins then
// fails (1.1.0-1.1.3: the scan found the LSM6DSO but init, which tried 0x6A first, did not). So: free the bus with 9
// clocks after every pin change and retry each step.
static void i2cBusClear(uint8_t sda, uint8_t scl) {
  pinMode(sda, INPUT_PULLUP); pinMode(scl, OUTPUT_OPEN_DRAIN);
  for (int i = 0; i < 9; i++) { digitalWrite(scl, LOW); delayMicroseconds(10); digitalWrite(scl, HIGH); delayMicroseconds(10); }
  pinMode(sda, OUTPUT_OPEN_DRAIN); digitalWrite(sda, LOW); delayMicroseconds(10); digitalWrite(sda, HIGH); delayMicroseconds(10);   // STOP
}
static bool probe(uint8_t a) { for (int t = 0; t < 3; t++) { Wire.beginTransmission(a); if (Wire.endTransmission(true) == 0) return true; delay(2); } return false; }
static bool wr3(uint8_t reg, uint8_t v) { for (int t = 0; t < 3; t++) { if (imuWrite(reg, v)) return true; delay(2); } return false; }

static void imuInit() {
  const uint8_t pins[2][2] = {{IMU_SDA, IMU_SCL}, {IMU_SCL, IMU_SDA}};   // the SH1.0 pin order differs between boards
  const uint8_t addrs[2] = {0x6A, 0x6B};
  for (auto &pp : pins) {
    Wire.end(); i2cBusClear(pp[0], pp[1]);
    bool b = Wire.begin((int)pp[0], (int)pp[1], (uint32_t)100000); Wire.setTimeOut(20); delay(2);
    if (g_imuDbg) Serial.printf("{\"imuInit\":\"pins sda=%u scl=%u begin=%d\"}\n", pp[0], pp[1], b);
    for (uint8_t a : addrs) {
      g_imuAddr = a; uint8_t who = 0;
      bool pr = probe(a);
      bool rd = pr && (imuReadN(0x0F, &who, 1) || imuReadN(0x0F, &who, 1));
      if (g_imuDbg) Serial.printf("{\"imuInit\":\"addr %02X probe=%d whoRead=%d who=%02X\"}\n", a, pr, rd, who);
      if (!rd || !imuWhoOk(who)) continue;
      g_imuWho = who; g_imuSda = pp[0]; g_imuScl = pp[1];
      imuWrite(0x12, 0x01); delay(30);                    // CTRL3_C: software reset (may NACK while resetting)
      bool w1 = wr3(0x12, 0x44), w2 = wr3(0x10, 0x40), w3 = wr3(0x11, 0x40);   // BDU+IF_INC, XL 104 Hz 2 g, G 104 Hz 250 dps
      uint8_t c2 = 0; bool rb = imuReadN(0x11, &c2, 1);
      if (g_imuDbg) Serial.printf("{\"imuInit\":\"writes %d%d%d readback CTRL2_G=%02X (%d)\"}\n", w1, w2, w3, c2, rb);
      g_imu = w1 && w2 && w3 && rb && c2 == 0x40;
      if (g_imu) { g_imuErr = 0; g_imuCal = false; return; }
    }
  }
  g_imuAddr = 0; g_imuWho = 0;
}

static void imuScan() {
  const uint8_t pins[2][2] = {{IMU_SDA, IMU_SCL}, {IMU_SCL, IMU_SDA}};
  Serial.print("{\"i2c\":[");
  bool first = true;
  for (auto &pp : pins) {
    Wire.end(); i2cBusClear(pp[0], pp[1]); Wire.begin((int)pp[0], (int)pp[1], (uint32_t)100000); Wire.setTimeOut(20);
    for (uint8_t a = 0x08; a < 0x78; a++) {
      Wire.beginTransmission(a);
      if (Wire.endTransmission() == 0) {
        uint8_t who = 0xFF; Wire.beginTransmission(a); Wire.write(0x0F);
        if (Wire.endTransmission(true) == 0 && Wire.requestFrom((int)a, 1) == 1) who = Wire.read();
        Serial.printf("%s{\"sda\":%u,\"scl\":%u,\"addr\":\"%02X\",\"who\":\"%02X\"}", first ? "" : ",", pp[0], pp[1], a, who);
        first = false;
      }
    }
  }
  Serial.println("]}");
  g_imu = false; g_imuCal = false; g_imuDbg = true; imuInit(); g_imuDbg = false;   // restore the normal setup, verbosely
}

static void setUp(const float *acc) {   // acc = specific force at rest = +1 g pointing up
  float u[3] = {acc[0], acc[1], acc[2]}; normalize(u);
  memcpy(g_up, u, sizeof u);
  float ref[3] = {1, 0, 0}; if (fabsf(u[0]) > 0.8f) { ref[0] = 0; ref[1] = 1; }
  cross(u, ref, g_e1); normalize(g_e1); cross(u, g_e1, g_e2); normalize(g_e2);
}

static void imuPoll() {
  if (!g_imu) { if (due(g_imuRetry)) { g_imuRetry = millis() + 5000; imuInit(); } return; }   // hot-plug / lost sensor
  if (!due(g_imuNext)) return;
  g_imuNext = millis() + 9;
  uint8_t st = 0; if (!imuReadN(0x1E, &st, 1)) { if (++g_imuErr > 50) g_imu = false; return; }
  if (!(st & 0x02)) return;                                // no new gyro sample yet
  uint8_t b[12]; if (!imuReadN(0x22, b, 12)) { if (++g_imuErr > 50) g_imu = false; return; }
  g_imuErr = 0;
  float g[3], a[3];
  for (int i = 0; i < 3; i++) { g[i] = (int16_t)(b[2 * i] | b[2 * i + 1] << 8); a[i] = (int16_t)(b[6 + 2 * i] | b[7 + 2 * i] << 8) * ACC_G_PER_LSB; }

  // 1 s stillness window -> bias + up vector
  if (!g_wN) g_wStart = millis();
  for (int i = 0; i < 3; i++) { g_wG[i] += g[i]; g_wG2[i] += g[i] * g[i]; g_wA[i] += a[i]; }
  g_wN++;
  if (millis() - g_wStart >= CAL_WINDOW_MS && g_wN > 20) {
    float mean[3], sd = 0, am[3];
    for (int i = 0; i < 3; i++) {
      mean[i] = g_wG[i] / g_wN; am[i] = g_wA[i] / g_wN;
      float var = g_wG2[i] / g_wN - mean[i] * mean[i]; sd = fmaxf(sd, sqrtf(fmaxf(var, 0)) * GYRO_DPS_PER_LSB);
    }
    float amag = sqrtf(am[0] * am[0] + am[1] * am[1] + am[2] * am[2]);
    bool stopped = vehFresh() && g_vehSpeed < 0.5f;
    // No vehicle data: a quiet gyro alone is not enough, a steady turn is quiet too. Kuga drive 2026-10-31 (CAN2 not
    // connected): the bias was re-zeroed in the middle of a 20 deg/s left turn and the yaw was then 10 deg/s off.
    // So without speed also require the window mean to stay within 1 deg/s of the current bias (on every axis) and
    // gravity within 3 deg of the current "up" (a turn tilts it by the centripetal acceleration, ~4-5 deg at 8 km/h).
    bool nearBias = true, upSame = true;
    if (g_imuCal) {
      for (int i = 0; i < 3; i++) if (fabsf(mean[i] - g_bias[i]) * GYRO_DPS_PER_LSB > 1.0f) nearBias = false;
      upSame = amag > 0.5f && (am[0] * g_up[0] + am[1] * g_up[1] + am[2] * g_up[2]) / amag > 0.99863f;   // cos 3 deg
    }
    // stopped vehicle: allow engine vibration (zero-mean); no vehicle data: quiet gyro, no change of bias or up
    bool still = (stopped && sd < 2.0f) || (!vehFresh() && sd < 0.5f && nearBias && upSame) || g_forceCal;
    if (still && amag > 0.8f && amag < 1.2f) {
      if (!g_imuCal || g_forceCal) memcpy(g_bias, mean, sizeof mean);
      else for (int i = 0; i < 3; i++) g_bias[i] += 0.3f * (mean[i] - g_bias[i]);
      setUp(am); g_imuCal = true; g_imuCalCount++; g_imuLastCal = millis(); g_forceCal = false;
    }
    memset(g_wG, 0, sizeof g_wG); memset(g_wG2, 0, sizeof g_wG2); memset(g_wA, 0, sizeof g_wA); g_wN = 0;
  }
  if (!g_imuCal) return;
  float w[3]; for (int i = 0; i < 3; i++) w[i] = (g[i] - g_bias[i]) * GYRO_DPS_PER_LSB;
  g_accY += dot3(w, g_up); g_accR += dot3(w, g_e1); g_accP += dot3(w, g_e2); g_accN++;
}

static int16_t toRaw(float dps) { float r = roundf(dps / GYRO_DPS_PER_LSB); return r > 32767 ? 32767 : r < -32768 ? -32768 : (int16_t)r; }

// ---------------- CAN1 ----------------
static void rx1() {
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) {
    g_rx1++; logFrame("", m.identifier, m.data_length_code, m.data, 0);
    if (m.identifier == 0x760) { g_lastForeign760 = millis(); if (m.data_length_code >= 8) g_foreignMask = m.data[7]; }
    else if (m.identifier == 0x123 && m.data_length_code >= 8) { memcpy(g_jb123, m.data, 8); g_last123 = millis(); }
    else if (m.identifier >= 0x610 && m.identifier <= 0x650 && (m.identifier & 0xF) == 0
             && !(g_lastForeign760 && millis() - g_lastForeign760 < SLOT_IGNORE_AFTER_MASTER_MS)) {
      int k = (m.identifier - 0x600) >> 4; uint32_t now = millis();
      if (!g_slotSeen[k] || now - g_slotSeen[k] > 2000) g_slotSince[k] = now;   // new continuous presence
      g_slotSeen[k] = now;
    }
  }
}

static uint8_t liveMask() { uint8_t m = 0x01; uint32_t now = millis(); for (int i = 1; i <= 5; i++) if (g_slotSeen[i] && now - g_slotSeen[i] < 2000) m |= 1 << i; return m; }

static uint8_t stableMask() {   // units present continuously for SLOT_STABLE_MS
  uint8_t m = 0x01; uint32_t now = millis();
  for (int i = 1; i <= 5; i++) if (g_slotSeen[i] && now - g_slotSeen[i] < 2000 && now - g_slotSince[i] >= SLOT_STABLE_MS) m |= 1 << i;
  return m;
}

static void updateReady() {
  g_stickyMask |= liveMask();
  uint8_t st = stableMask();
  if (g_savedMask && g_ready && (st | g_savedMask) != g_savedMask) {   // a unit added after installation, present >= 10 s
    g_savedMask |= st; g_prefs.putUChar("mask", g_savedMask);
  }
  if (g_ready) return;
  uint32_t now = millis();
  if (g_savedMask) g_ready = (g_stickyMask & g_savedMask) == g_savedMask || now > READY_MAX_MS;
  else g_ready = now > FIRST_INSTALL_LISTEN_MS;
  if (g_ready) {
    if (!g_savedMask && g_stickyMask != 0x01) { g_savedMask = g_stickyMask; g_prefs.putUChar("mask", g_savedMask); }
    g_stickyMask |= g_savedMask;                         // declare the full installed set, even if a unit is missing
  }
}

// Averages the gyro over one burst period and feeds the "Y 1" stream. Runs all the time, so the values also exist while a
// real master (ME8) is on the bus and this board only listens (needed to compare our yaw with the ME8's 0x703).
static bool g_yawStill = false;   // vehicle known to stand still: gyro output forced to 0 (the ME8 shows <= 0.15 deg/s while standing)
static void imuAverage() {
  bool imuOut = g_imu && g_imuCal;
  if (imuOut && g_accN) { g_yaw = g_accY / g_accN; g_roll = g_accR / g_accN; g_pitch = g_accP / g_accN; g_accY = g_accR = g_accP = 0; g_accN = 0; }
  // A standing vehicle cannot yaw, but engine vibration made our raw yaw reach 2.3 deg/s (sd 0.34) where the ME8 stays within
  // 0.15. Only with vehicle speed data (fresh, or the speed test override); without it the raw value passes through.
  g_yawStill = imuOut && ((g_testSpeed >= 0) ? g_testSpeed == 0 : (vehFresh() && g_vehSpeed < 0.5f));
  if (g_yawStill) { g_yaw = 0; g_roll = 0; g_pitch = 0; }
  if (g_yStream) Serial.printf("y %lu %.3f %.3f %.3f %d %.2f %.2f %.2f\n", millis(), g_yaw, g_roll, g_pitch, imuOut, g_up[0], g_up[1], g_up[2]);
}

static void masterBurst() {
  bool imuOut = g_imu && g_imuCal;
  int16_t y = toRaw(g_yaw), r = toRaw(g_roll), pt = toRaw(g_pitch);
  for (int k = 0; k < ME6_BURST_N; k++) {
    can_frame_t f = me6_burst[k];
    if (f.id == 0x760) {
      f.data[0] = outBlink(); f.data[2] = outSpeed(); f.data[7] = g_stickyMask;
      if (imuOut) { f.data[1] = 0xEF; f.data[5] = (uint16_t)y >> 8; f.data[6] = (uint16_t)y & 0xFF; }   // like the ME8: gyro available + yaw (left +)
      else        { f.data[1] = 0xAF; f.data[5] = 0; f.data[6] = 0; }
    }
    else if (f.id == 0x703) {
      f.data[0] = 0x80;
      if (imuOut) {
        int16_t ny = -y, nr = -r, np = -pt;                // 0x703 = -(deg/s)/0.00875 (x -0.00875 gives deg/s, left +)
        f.data[1] = (uint16_t)ny >> 8; f.data[2] = (uint16_t)ny & 0xFF; f.data[3] = (uint16_t)nr >> 8; f.data[4] = (uint16_t)nr & 0xFF;
        f.data[5] = (uint16_t)np >> 8; f.data[6] = (uint16_t)np & 0xFF;
      } else { memcpy(&f.data[1], gyro_seq[g_gyroIdx], 6); g_gyroIdx = (g_gyroIdx + 1) % GYRO_SEQ_N; }
    }
    else if (f.id != 0x700) continue;
    send1(f.id, f.len, f.data);
  }
}

static void status() {
  bool jbFresh = g_last123 && millis() - g_last123 < 1500;
  Serial.printf("{\"fw\":\"" FW_VERSION "\",\"master\":%d,\"foreignMaster\":%d,\"jb123\":\"%02X %02X %02X %02X %02X %02X %02X %02X\",\"jbOk\":%d,\"mask\":%u,\"savedMask\":%u,\"ready\":%d,\"live\":%u,"
                "\"veh\":{\"chip\":%d,\"locked\":%d,\"kbps\":%d,\"mhz\":%d,\"fresh\":%d,\"src\":\"%s\",\"speed\":%.1f,\"blink\":%u,\"frames\":%lu,\"all\":%lu,\"forced\":%d,\"filtered\":%d,\"ack\":%d},"
                "\"prof\":{\"en\":%d,\"id\":\"%lX\",\"ext\":%d,\"byte\":%u,\"be\":%d,\"scale\":%g},"
                "\"imu\":{\"ok\":%d,\"addr\":\"%02X\",\"who\":\"%02X\",\"sda\":%u,\"cal\":%d,\"still\":%d,\"cals\":%lu,\"calAge\":%lu,\"yaw\":%.2f,\"roll\":%.2f,\"pitch\":%.2f,\"up\":[%.2f,%.2f,%.2f],\"bias\":[%.2f,%.2f,%.2f]},"
                "\"out\":{\"speed\":%u,\"blink\":%u},\"test\":{\"speed\":%d,\"blink\":%d,\"disp\":\"%02X %02X\"},\"rx1\":%lu,\"tx1\":%lu,\"uptime\":%lu}\n",
    g_master, foreignMaster(), g_jb123[0], g_jb123[1], g_jb123[2], g_jb123[3], g_jb123[4], g_jb123[5], g_jb123[6], g_jb123[7],
    jbFresh && !(g_jb123[7] & 0x80) && (g_jb123[7] & 0x3F) == (g_stickyMask & 0x3F), g_stickyMask, g_savedMask, g_ready, liveMask(),
    g_vehChip, g_vehLocked, VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1], vehFresh(), g_vehSrc, g_vehSpeed, g_vehBlink, g_vehSpeedFrames, g_vehFrames, g_vehForced, g_vehFiltered, g_vehAck,
    g_pEn, (unsigned long)g_pId, g_pExt, g_pByte, g_pBE, g_pScale,
    g_imu, g_imuAddr, g_imuWho, g_imuSda, g_imuCal, g_yawStill, g_imuCalCount, g_imuLastCal ? (millis() - g_imuLastCal) / 1000 : 0, g_yaw, g_roll, g_pitch,
    g_up[0], g_up[1], g_up[2], g_bias[0] * GYRO_DPS_PER_LSB, g_bias[1] * GYRO_DPS_PER_LSB, g_bias[2] * GYRO_DPS_PER_LSB,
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
    case 'I': imuScan(); break;
    case 'Y': g_yStream = a.toInt() != 0; break;
    case 'W': g_watch = a.toInt() != 0; break;      // bench: never become master (watch an ME8). Not saved, cleared by a reboot.
    case 'Z': g_forceCal = true; memset(g_wG, 0, sizeof g_wG); memset(g_wG2, 0, sizeof g_wG2); memset(g_wA, 0, sizeof g_wA); g_wN = 0; break;
    case 'M': g_savedMask = strtoul(a.c_str(), nullptr, 16) & 0x3F; if (g_savedMask) g_savedMask |= 0x01;
              g_prefs.putUChar("mask", g_savedMask);
              // explicit admin action: declare the new set right away (may shrink) and forget units heard so far,
              // otherwise the old in-RAM set was written straight back (RAC-700 install). Cycle the JB afterwards.
              g_stickyMask = g_savedMask ? g_savedMask : liveMask();
              for (int i = 1; i <= 5; i++) if (!(g_stickyMask & (1 << i))) g_slotSince[i] = millis();
              break;
    case 'P': {
      // P <id> <byte> <BE|LE> <scale> [X]
      char ids[12] = "", en[4] = "BE", x[4] = ""; unsigned b = 0; float sc = 0.01f;
      int n = sscanf(a.c_str(), "%11s %u %3s %f %3s", ids, &b, en, &sc, x);
      uint32_t id = strtoul(ids, nullptr, 16);
      if (n < 1 || id == 0) { g_pEn = false; }
      else if (n >= 4 && b <= 6 && sc > 0) { g_pEn = true; g_pId = id; g_pByte = b; g_pBE = toupper(en[0]) == 'B'; g_pScale = sc; g_pExt = toupper(x[0]) == 'X' || id > 0x7FF; }
      else { Serial.println("{\"error\":\"P <id hex> <byte 0-6> <BE|LE> <scale> [X]\"}"); return; }
      g_prefs.putBool("pen", g_pEn); g_prefs.putULong("pid", g_pId); g_prefs.putUChar("pbyte", g_pByte);
      g_prefs.putBool("pbe", g_pBE); g_prefs.putFloat("psc", g_pScale); g_prefs.putBool("pext", g_pExt);
      vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]); g_vehLastMs = 0; g_vehSrc[0] = 0;   // reopen filters for the new message
      break; }
    case 'C': if (a.equalsIgnoreCase("auto")) { g_vehForced = false; g_vehLocked = false; g_vehProbeNext = millis(); g_prefs.putBool("vforce", false); }
              else { int kb = a.toInt(), sp = a.indexOf(' '), mz = sp > 0 ? a.substring(sp + 1).toInt() : 16;
                     for (int i = 0; i < 6; i++) if (VEH_CFG[i][0] == kb && VEH_CFG[i][1] == mz) g_vehCfg = i;
                     g_vehForced = g_vehLocked = vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
                     g_prefs.putUChar("vcfg", g_vehCfg); g_prefs.putBool("vforce", g_vehForced); }
              break;
    case 'A': g_vehAck = a.toInt() != 0; vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]); break;   // filters reopen, re-applied on next speed frame
    default: Serial.println("{\"error\":\"commands: ? T <kmh> B L|R|0 D <b0> <b1> L 1|0 A 1|0 P <id> <byte> <BE|LE> <scale> [X] C <kbps> <mhz>|auto M <hex>|0 Z I\"}"); return;
  }
  status();
}

void setup() {
  Serial.begin(115200); Serial.setTxTimeoutMs(2);
  g_t0us = micros();
  g_prefs.begin("veh", false);
  twaiStart(false);   // normal mode from the start: ACK everything, transmit only as master / display test
  g_vspi = new SPIClass(FSPI); g_vspi->begin(V_SCK, V_MISO, V_MOSI, V_CS); pinMode(V_INT, INPUT_PULLUP);
  g_mcp = new MCP2515(V_CS, 10000000, g_vspi);
  g_vehCfg = g_prefs.getUChar("vcfg", 0) % 6;
  g_savedMask = g_prefs.getUChar("mask", 0);
  g_pEn = g_prefs.getBool("pen", false); g_pId = g_prefs.getULong("pid", 0); g_pByte = g_prefs.getUChar("pbyte", 0);
  g_pBE = g_prefs.getBool("pbe", true); g_pScale = g_prefs.getFloat("psc", 0.01f); g_pExt = g_prefs.getBool("pext", false);
  g_vehChip = vehInit(VEH_CFG[g_vehCfg][0], VEH_CFG[g_vehCfg][1]);
  g_vehForced = g_vehLocked = g_vehChip && g_prefs.getBool("vforce", false);
  g_vehProbeNext = millis() + VEH_PROBE_MS;
  imuInit();
}

void loop() {
  static String line; static uint32_t nextBurst = 0, nextDisp = 0;
  rx1();
  vehPoll();
  imuPoll();
  static uint32_t nextImuOut = 0; if (due(nextImuOut)) { nextImuOut = millis() + ME6_PERIOD_MS; imuAverage(); }
  twai_status_info_t s;
  if (twai_get_status_info(&s) == ESP_OK) { if (s.state == TWAI_STATE_BUS_OFF) twai_initiate_recovery(); else if (s.state == TWAI_STATE_STOPPED) twai_start(); }

  // expire tests
  if (g_testSpeed >= 0 && due(g_testSpeedUntil)) g_testSpeed = -1;
  if (g_testBlink >= 0 && due(g_testBlinkUntil)) g_testBlink = -1;
  if ((g_disp[0] || g_disp[1]) && due(g_dispUntil)) { g_disp[0] = g_disp[1] = 0; g_dispClearUntil = millis() + 1500; }
  bool dispTx = g_disp[0] || g_disp[1] || !due(g_dispClearUntil);

  updateReady();
  bool wantMaster = !foreignMaster() && g_ready && !g_watch;
  bool wantTx = wantMaster || dispTx;   // decides what is transmitted; the controller itself stays in normal mode
  (void)wantTx;
  if (g_listen) twaiStart(false);
  g_master = wantMaster;

  if (g_master && due(nextBurst)) { nextBurst = millis() + ME6_PERIOD_MS; masterBurst(); }
  if (dispTx && due(nextDisp)) { nextDisp = millis() + 100; uint8_t d[8] = {g_disp[0], g_disp[1], 0, 0, 0, 0, 0, 0}; send1(0x1FF, 8, d); }   // only during a display test

  while (Serial.available()) { char ch = Serial.read(); if (ch == '\n' || ch == '\r') { handleLine(line); line = ""; } else if (line.length() < 64) line += ch; }
}
