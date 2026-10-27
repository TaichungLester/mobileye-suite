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

## The MOIS reads the yaw from our 0x760

Second run, 25 s, board rotated by hand (up to 287 deg/s), logging our 0x760 and the MOIS 0x663 (bytes 5-6 echo the yaw
the MOIS received, byte1 bit6 = gyro valid). `ME6/gyro_mois_echo.log`.

| Check | Result |
|---|---|
| MOIS 0x663 bytes 5-6 against our 0x760 bytes 5-6 | 801 of 802 frames with the gyro-valid flag (0xC7) equal a transmitted value to one LSB; median delay 50 ms, maximum 122 ms |
| Sign | 771 of 771 agree for |yaw| > 5 deg/s |
| MOIS 0x663 byte2 (speed echo) | 9 for a transmitted 10 km/h (the MOIS shows one less than it receives, as before) |
| Gyro invalid | 95 of 899 frames have byte1 0x87 and yaw 0: the MOIS rejected the value when our yaw was 116 deg/s or more (median 202); frames with the gyro valid reached 239 deg/s, so it is not a plain threshold on the instantaneous value |

The hand rotation is far beyond a vehicle (the drives in this repository peaked at about 30 deg/s), so the invalid frames are
a bench artefact. What the MOIS does with the turn rate (warning thresholds, lateral TTC) is internal and not visible on
the bus. To judge it, drive with this board as master and compare the side-display alerts with those given with the ME8.
