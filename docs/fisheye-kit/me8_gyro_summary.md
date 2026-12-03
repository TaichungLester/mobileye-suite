# ME8 gyro (0x703 / 0x760): consolidated findings

Last update 2026-10-31. Context: an ESP32-S3-CAN-2CH board replaces the ME8 master on the Mobileye Shield+/Fisheye
Junction Box (JB) CAN-A (500 kbps, 11-bit) so a MOIS fisheye side unit runs without an ME8. CAN1 = JB CAN-A,
CAN2 = vehicle CAN (listen-only, vehicle speed). Optional LSM6DSO IMU on the board.
All values: deg/s = raw_int16 * (-0.00875) unless stated. Detailed records: `docs/me8_gyro_turn_test_2026-10-16.md`,
`me8_roll_pitch_2026-10-27.md`, `gyro_can_encoding_2026-10-27.md`, `me6_gyro_left_turn_2026-10-31.md`,
`gyro_vs_me8_kuga_2026-10-31.md`, `update_decision_no_gyro_2026-10-31.md`, `me8_er20_gyro_2026-10-31.md`,
`me8_703_bench_axes_2026-10-31.md`.

## 1. 0x703 message (DLC 7)

- byte0: bit7 = gyro data available. ME8 sends 0x88 or 0x84 (bits 2-3 meaning unknown), ME6 0x80. JB and MOIS accept 0x80.
- bytes1-2 yaw, bytes3-4 roll, bytes5-6 pitch: signed 16-bit big-endian, x(-0.00875) deg/s, range about +-286 deg/s.
  (gyro.dbc calls them X/Y/Z; the ME6 protocol defines only bytes1-2, bytes3-6 reserved.)
- Rate on the ME8: about 6-9 Hz (8.3 Hz on the bench).
- Keeps running when the ME8 has no vehicle CAN (display Er-20): 8.3 Hz, byte0 0x88, normal values. The ME8 gyro does
  not depend on vehicle speed.

## 2. Signs, zero and axes

- Yaw positive = LEFT turn. Measured on the ME8 several times (2026-10-16: left +88.1 deg / right -89.6 deg over ~90 deg
  turns) and on the Shield+ ME6.
- Bias-free: standstill within +-0.15 deg/s (sd ~0.15).
- Roll positive = left side down, pitch positive = nose down (signs inferred from a fit against our IMU, not from a
  directly observed event).
- The ME8 output is a FIXED rotation of its sensor axes into "vehicle axes", about 12 deg about its own pitch axis
  (bench test with our IMU fixed to the ME8, ME8 lying on its back: its "yaw" stayed a body-fixed, now horizontal axis).
  It does NOT level with gravity. The rotation is presumably the stored mounting calibration (camera pitch); not yet
  checked against the calibration value.
- In a car this gives almost pure vehicle axes: fit against our gravity-levelled IMU was a near-permutation, gains
  0.97-1.03, cross terms <= 0.1.
- The Shield+ ME6 instead reports raw tilted sensor axes (left turn split over bytes1-2 and 5-6, ~33 deg), with a
  standstill bias of about -0.8 deg/s.

## 3. Yaw in 0x760 and the side unit

- ME8 0x760 byte1 = 0xEF normally (bit7 speed available, bit6 gyro available); 0x56 in Er-20 (speed bit clear, gyro bit
  still set). ME6 and a gyro-less emulator send 0xAF (gyro bit clear).
- ME8 0x760 bytes5-6 = +yaw/0.00875, signed 16-bit big-endian (= -(0x703 yaw raw)).
- MOIS echoes it in 0x663 bytes5-6 (0x663 byte1 0xC7 = gyro valid, 0x87 = invalid), ~50 ms later: the side unit reads
  the yaw from 0x760.
- The ME6 system never sent yaw in 0x760, and its side unit still warned (PCW / danger zone) in turns.
- How MOIS/BSIS use the yaw (thresholds, lateral TTC) is internal; use of roll/pitch is unknown.

## 4. Junction Box

- 0x123 byte6: bit7 = gyro message correct, bit6 = gyro message available.
- Exact-zero 0x703 is ACCEPTED when 0x760 byte1 = 0xEF (2010/2010 frames healthy over 150 s on the Kuga). On the bench
  with 0x760 byte1 = 0xAF, constant zeros were rejected within 20 s; a replayed real sequence passes.
- Error codes (0x700 byte3, 0x610-0x650 byte3, 0x123 bytes0-5): bit0 1 = no error, 0 = error; bits1-7 read as two hex
  digits = display code. ME8 0x700 byte3 0x40 -> Er-20 (no vehicle CAN). MOIS 0x630 byte3 0x2C -> Er-16.

## 5. Our implementation (esp32_vehicle 1.2.2)

- No IMU: 0x703 replays a recorded ME6 sequence, 0x760 byte1 0xAF (= ME6 behaviour).
- With LSM6DSO (104 Hz, +-250 dps, 8.75 mdps/LSB = the 0x703 scale): gravity "up" from the accelerometer while still,
  yaw = (gyro - bias) . up (true vertical rate for any mounting); roll/pitch about two arbitrary horizontal sensor axes
  (not aligned to vehicle axes). Output like the ME8: 0x703 = -(deg/s)/0.00875, 0x760 byte1 0xEF, bytes5-6 = +yaw/0.00875.
  Vehicle speed known and < 0.5 km/h -> all three sent as 0.
- Bias re-zero: with speed only at speed < 0.5 km/h (gyro sd < 2 deg/s); without speed (1.2.1) sd < 0.5 deg/s AND mean
  within 1 deg/s of the current bias AND gravity within 3 deg of the current up (1.2.0 re-zeroed in steady turns).
- CAN1 always in normal mode (1.2.2): ACKs every frame, transmits only as master. Lets the board watch an ME8 alone.
- Validation vs ME8 (Kuga 2026-10-31, 1.2.1, 6 turns): integrated angle ours/ME8 1.02-1.06 (mean 1.04), signs all
  correct, standstill sd 0.14 vs ME8 0.15.

## 6. Open

- Is the ~12 deg rotation the ME8's stored camera-pitch calibration? (read the calibration in the Mobileye software).
- Exact ME8 gain (needs a slow constant-rate turntable; hand rotations are too fast for its ~8 Hz output).
- Direct physical check of roll/pitch signs; meaning of 0x703 byte0 bits 2-3; whether MOIS/BSIS use roll/pitch.
