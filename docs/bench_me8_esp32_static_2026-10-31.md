# Bench: ME8 + ESP32 with IMU, 60 s static recording, 2026-10-31

## Setup (confirmed before recording, read-only queries)

- ESP32-S3-CAN-2CH, firmware **esp32_vehicle 1.2.2** (release image, Kuga profile), MAC b8:1f:3f:d1:dd:20.
- LSM6DSO IMU on the SH1.0 port (I2C 0x6A, WHO 0x6C), fixed flat to the ME8 housing, ME8 lying on its back (lens up).
- Wiring: ESP32 CAN1 to the ME8 CAN-A, CAN1 120R jumper on. No JB, no MOIS, no vehicle CAN on CAN2 (0 frames).
- CAN1 mode: normal mode, **ACK only**. The board saw the ME8's 0x760 (`foreignMaster` 1) and was not master
  (`master` 0) during the whole capture. **TX counter `tx1` stayed 0 from boot to the end: the ESP32 transmitted no
  frame.** No simulation settings or CAN modes were changed; no reflash. Only logging switches (`L`, `Y`) and status
  queries (`?`) were used, and the serial port was closed afterwards.
- Everything stationary on the desk.

## Files (in `ME6/`, not in this repository)

| File | Content |
|---|---|
| `bench_me8_esp32_static_2026-10-31.log` | Raw board output with PC time. CAN lines: id, DLC, all bytes, `flags` 0 = RX from the bus, 1 = TX by the ESP32 (none), board time. IMU `y` lines and status JSON every 5 s. |
| `bench_me8_esp32_static_2026-10-31_can.csv` | CAN frames: pc_time_s, board_time_s, dir, id_hex, dlc, bytes_hex |
| `bench_me8_esp32_static_2026-10-31_imu.csv` | IMU: pc_time_s, board_ms, yaw_dps, roll_dps, pitch_dps, imu_out, up_x, up_y, up_z |

IMU quantities: yaw / roll / pitch in deg/s after bias correction; yaw = rotation about gravity up, roll/pitch about two
horizontal sensor axes; up = unit gravity vector in the sensor frame; bias (status JSON) in deg/s, sensor frame.
The firmware does not output the uncorrected raw gyro; it can be derived as w_sensor + bias
(w_sensor = yaw*up + roll*e1 + pitch*e2, see `me8_703_bench_axes_2026-10-31.md`).

## Source of each value

- **From the ME8 (all RX)**: every CAN frame in the files (0x410-0x413, 0x593, 0x700, 0x703, 0x712-0x71A, 0x727, 0x760).
- **From the ESP32**: only the IMU stream and status JSON (USB). No CAN frame came from the ESP32. Nothing in these files
  is a replayed or simulated packet.

## Summary

Capture 60.0 s, 37 256 CAN frames (all RX), 809 IMU samples, 17 status samples.

| ID (all RX, from the ME8) | Frames | Rate |
|---|---|---|
| 0x700, 0x760, 0x727, 0x410-0x413, 0x593, 0x712-0x71A | 2159-2160 each | 36.0 Hz |
| 0x703 | 540 | 9.0 Hz |
| 0x123, 0x663 | 0 | (no JB, no MOIS) |

ME8 status:
- 0x700 = `00 20 00 40 60 00 00 00` in all frames: byte3 0x40 = error active, code 0x20 = **Er-20** (no vehicle CAN).
  Taken from the CAN data; the ME8's own display was not checked, no other error code seen.
- 0x760 byte1 = 0x56 (speed available bit7 = 0, gyro available bit6 = 1); speed byte 0. **Vehicle speed not valid.**

Gyro at rest (deg/s):

| Channel | ME8 0x703 mean | ME8 sd | IMU mean | IMU sd |
|---|---|---|---|---|
| yaw | -0.0005 | 0.036 | +0.0001 | 0.011 |
| roll | +0.0001 | 0.033 | -0.0001 | 0.009 |
| pitch | -0.0011 | 0.034 | -0.0002 | 0.011 |

- ME8 0x703 byte0 = 0x88 in all 540 frames.
- IMU bias (sensor frame) about (0.36, -0.16, -0.03) deg/s, stable; automatic re-zero ran about once per second (no
  vehicle speed, gyro quiet, rule of 1.2.1). Up vector (-0.08, 0.06, 1.00).
- Note: the ME8 roll/pitch channels are not the IMU's roll/pitch axes here (the ME8 lies on its back), compare only the
  noise level at rest.

0x703 vs 0x760 yaw: **consistent**. Every one of the 540 0x703 yaw values appears in the ME8's 0x760 bytes5-6 within
+-50 ms (median lag 0 ms), with 0x760 = -(0x703 raw). The 0x760 yaw is updated more often (about 30 value changes per
second against 7.4 for 0x703), so 0x760 carries the same yaw at a higher rate.

No driving test: the setup is on a desk.
