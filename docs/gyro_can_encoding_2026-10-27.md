# Gyro encoding on the CAN-A bus, board as master, 2026-10-27

esp32_vehicle 1.2.0 as master (ME8 removed), JB healthy (`01 00 00 01 00 00 C9 09`), MOIS on the JB. The board was rotated by
hand about both the vertical axis (yaw) and the horizontal axes (roll, pitch) with the speed override `T 10` (so the yaw is not forced to 0), 30 s, 404 bursts. Every transmitted frame was compared
with the firmware's internal yaw/roll/pitch stream (`Y 1`). Raw log `ME6/gyro_can_encoding.log` (not in this repository).

| Check | Result |
|---|---|
| 0x703 bytes 1-2 (yaw), 3-4 (roll) against the internal values | max difference 0.005 deg/s, below one LSB (0.00875 deg/s) |
| 0x703 yaw against 0x760 bytes 5-6 in the same burst | identical in all 404 pairs |
| Sign for |yaw| > 5 deg/s | 363 of 363 agree |
| 0x760 byte1 | 0xEF in every frame (gyro available, like the ME8) |
| 0x760 byte7 | 0x09 (master + MOIS) |
| 0x703 byte0 | 0x80 (the ME8 sends 0x88; the JB and the MOIS accept 0x80) |
| Pitch | 2 of 404 bursts differ by up to 10.5 deg/s: the value hit the int16 limit (+-286.72 deg/s) |

Encoding as implemented: 0x703 bytes 1-6 = -(deg/s)/0.00875 as signed 16-bit big-endian for yaw, roll, pitch;
0x760 bytes 5-6 = +(deg/s)/0.00875. Left turn = positive deg/s. This matches the ME8 measurements of 2026-10-16.

Not checked here: that the MOIS reads the turn rate from 0x760 (its 0x663 bytes 5-6 echoed the ME8's value on 2026-10-16),
and any warning behaviour that depends on it.
