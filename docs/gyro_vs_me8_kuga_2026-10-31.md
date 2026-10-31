# ME8 gyro and LSM6DSO compared on the Kuga, 2026-10-31 (re-zero fix 1.2.1)

Setup: Ford Kuga, ME8 on the windscreen as master with JB + MOIS on CAN-A. Our ESP32-S3-CAN-2CH with the LSM6DSO
listening on CAN-A (`W 1`, never master), **CAN2 not connected** (no vehicle speed for our board). Gyro zeroed with `Z`
while the ME8 reported 0 km/h. Logged together: ME8 0x703 / 0x760 (`L 1`) and our yaw stream (`Y 1`).
Raw logs (not in this repository): `ME6/me8_gyro_kuga_2026-10-31.log` (run 1, firmware 1.2.0),
`ME6/me8_gyro_kuga_2026-10-31_run2.log` (run 2, firmware 1.2.1).

## Side finding: CAN2 wiring knocked out the ME8's speed

While our CAN2 was wired to the Kuga CAN, the ME8 lost its vehicle speed: ME8 0x700 byte3 = 0x40 (error active,
error-code field 0x20 = **Er-20**, "no vehicle CAN", the code shown on the display), 0x760 byte1 = 0x40 (speed-available bit clear, 0xEF before), JB 0x123 = `40 00 00 01 00 00 C9 89`, side display
red flashing. With our CAN2 removed and the Kuga CAN back on the JB, everything returned to normal (`01 00 00 01 00 00
C9 09`, 0x760 byte1 0xEF). Our CAN2 is listen-only, so the cause is the wiring point, not our transmission. Tap the
vehicle CAN somewhere that does not disturb the ME8's own CAN input.

## Run 1 (1.2.0): our yaw was re-zeroed in the middle of a turn

Driver: right, left, left, left. The ME8 recorded the four lefts as +84, +95, +84, +84 deg (net heading +354 deg over
the run, one block), the right as -35 deg.

Our board matched the ME8 within 1-2 deg/s until 142 s. Then, during a steady +20 deg/s left turn, its up vector changed
(re-zero) and the yaw dropped by about 10 deg/s; it read -7 to -10 deg/s while standing afterwards. More re-zeros at
147 s and 158 s. Standstill sd 1.55 deg/s (ME8 0.14).

Cause: without vehicle speed the stillness test only required a quiet gyro (sd < 0.5 deg/s in a 1 s window), and a
steady turn is quiet, so the turn rate was taken as the bias.

## Fix (esp32_vehicle 1.2.1, commit cd65a05)

Without vehicle speed a re-zero now also requires the window mean within 1 deg/s of the current bias on every axis and
gravity within 3 deg of the current up vector (a turn tilts it by the centripetal acceleration, about 4-5 deg at 8 km/h).
With vehicle speed the rule is unchanged: re-zero only at speed 0.

## Run 2 (1.2.1)

Driver: right, left, right, right, right, right. Max speed 23 km/h.

| Turn | ME8 | Ours | Ours / ME8 | Peak ME8 | Peak ours |
|---|---|---|---|---|---|
| right | -105.6 deg | -109.4 deg | 1.04 | -18.1 | -19.0 |
| left | +82.4 deg | +83.7 deg | 1.02 | +23.0 | +23.6 |
| right | -83.6 deg | -87.4 deg | 1.04 | -33.5 | -34.7 |
| right | -94.8 deg | -99.6 deg | 1.05 | -17.4 | -18.0 |
| right | -95.2 deg | -99.1 deg | 1.04 | -24.4 | -25.3 |
| right | -80.3 deg | -84.9 deg | 1.06 | -27.9 | -29.0 |

- The six turns and their signs match the driver's sequence.
- 19 automatic re-zeros, all with our yaw near 0 (standing or driving straight); **none during a turn**.
- Standstill yaw: ours mean -0.003 deg/s, sd 0.14; ME8 +0.006, sd 0.15 (run 1: ours sd 1.55).
- Scale: ours reads 2-6 % above the ME8 (mean 1.04). On 2026-10-27 ours read 3-10 % below, but that drive also had no
  vehicle speed and was probably pulled down by the same re-zero problem, so run 2 is the better figure. Part of the
  remaining difference can come from integrating the ME8's slower 0x703 (about 9 Hz) against ours (13 Hz).

## Consequences

- 1.2.1 is needed for any board with the gyro that may run without vehicle speed (CAN2 lost or not wired). With CAN2
  speed present 1.2.0 already behaves correctly.
- The `release/` folder still holds 1.2.0; build a 1.2.1 release before the next production batch with the gyro.
- Boards without the gyro are unaffected (the gyro code is not active), see `update_decision_no_gyro_2026-10-31.md`.
