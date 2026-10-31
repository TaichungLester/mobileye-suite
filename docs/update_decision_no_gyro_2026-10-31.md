# Do boards without a gyro chip need updating? 2026-10-31

Decision: **no**. Boards installed without the LSM6DSO keep their current firmware.

## Why

- Every `esp32_vehicle` change after v1.0.0 (1.1.0 to 1.2.0) concerns the gyro chip: LSM6DSO support, I2C fixes, yaw = 0
  while stopped, yaw in 0x760 like the ME8.
- Without the chip, 1.2.0 behaves exactly like 1.0.0: 0x703 replays the recorded ME6 sequence and 0x760 byte1 = 0xAF
  (gyro not available). The standstill zeroing is gated on a working, calibrated IMU
  (`g_yawStill = imuOut && ...`, `imuOut = g_imu && g_imuCal`).
- The RAC-700 board installed on 2026-10-05 runs commit e964d57: all camera-set fixes included, functionally 1.0.0
  (only the `fw` field in the status is missing).
- The ME6 left-turn recordings (`me6_gyro_left_turn_2026-10-31.md`) show the original Shield+ ME6 never sent yaw in
  0x760, and its left side unit still raised PCW and danger-zone warnings in the turn. Running without a real yaw rate is
  the ME6 behaviour.

## When to update

- When a gyro chip is fitted: flash 1.2.0 (or later) at the same time.
- New boards may be flashed with 1.2.0 from the start; without a chip they behave the same as 1.0.0.

## Open check before shipping boards with a gyro chip

With the chip, 1.2.0 sends all three axes as exactly 0 while the vehicle speed is below 0.5 km/h. On the bench
(2026-09-21) a constant all-zero 0x703 made the JB clear its "gyro message correct" bit (0x123 byte6 0xC1 -> 0x41).
The 1.2.0 test with the JB (`gyro_can_encoding_2026-10-27.md`) ran with the `T 10` speed override, so the standstill
case was never checked with a JB.

Test: board with the chip as master, JB + MOIS, vehicle stopped (or `T 0`) for a few minutes. Pass = 0x123 stays
`01 00 00 01 00 00 C9 09` and the side display shows no ER. If the JB flags the gyro, send the bias-compensated small
values instead of exact zeros (the ME8 stays within +-0.04 deg/s, not exactly 0).

Boards without the chip are not affected.

## Result of the open check (Kuga, 2026-10-31)

Board with the LSM6DSO, firmware 1.2.1, took over as master after the ME8 was unplugged (JB + MOIS on CAN-A, vehicle
standing, speed override `T 0` so the standstill zeroing was active). Recorded 150 s before the supply was lost
(raw log `ME6/standstill_zero_test_2026-10-31.log`, not in this repository):

| Item | 150 s as master |
|---|---|
| Board 0x703 | 2010 of 2010 frames `80 00 00 00 00 00 00` |
| Board 0x760 | 2010 of 2010 frames `00 EF 00 00 00 00 00 09` (gyro available, yaw 0) |
| JB 0x123 | 2010 of 2010 frames `01 00 00 01 00 00 C9 09`, the same in every 30 s slice |
| MOIS 0x630 byte3 | 0x01 (no error) throughout |

The JB accepts exact zeros when 0x760 declares the gyro available (0xEF). On the bench on 2026-09-21 the JB rejected
zeros within 20 s, but then 0x760 byte1 was 0xAF (gyro not available). The planned 5 min run and the 1 min control with
real gyro values were cut short by the power loss; a full 5 min run would add margin, the result already covers 7x the
time the bench rejection took.
