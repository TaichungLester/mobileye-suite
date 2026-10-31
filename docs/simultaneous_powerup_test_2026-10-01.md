# Bench test: simultaneous power-up, 2026-10-01

Board: ESP32-S3-CAN-2CH running `esp32_vehicle` (commit 83d94c6), powered from the DC terminal of the same supply as
the Junction Box, MOIS fisheye (Slave port) and side display; USB unplugged during each power cycle.

## Why

The JB latches the unit mask from the first 0x760 it sees. In the vehicle the kit, JB and side units power up together
and the side units start last, so a fixed 2.5 s listen window could declare an incomplete mask (JB then reports
`C1 01`, side unit not acknowledged, until the next power cycle).

## Firmware behaviour under test

- Installation learning: first boot without a saved set listens 8 s and saves the camera set (here 0x09 = master + MOIS).
- Every later boot holds the first 0x760 until every saved unit is transmitting (max 20 s).

## Result (power off 5 s, on, read status after ~30 s)

| Run | Kit declared mask | JB 0x123 | MOIS |
|---|---|---|---|
| 1 | 0x09 | `01 00 00 01 00 00 C9 09` | normal |
| 2 | 0x09 | `01 00 00 2C 00 00 C9 89` | 0x630 byte3 = 0x2C: error active, error-code field 0x16 = Er-16 (inferred, display not checked); byte4 0x40 = maintenance; transmitting on and off about every 8 s |
| 3 | 0x09 | `01 00 00 01 00 00 C9 09` | normal, 539 frames / 15 s |
| 4 | 0x09 | `01 00 00 01 00 00 C9 09` | normal, 540 frames / 15 s |
| 5 | 0x09 | `01 00 00 01 00 00 C9 09` | normal, 539 frames / 15 s |

- The JB acknowledged the MOIS on every run; the latching problem is solved.
- Run 2 was a MOIS-side fault (the JB correctly flagged it as a system error). Per the tester the USB cable was plugged
  in too early, while the system was still powering up; runs 3-5 with the USB plugged in later were all normal.
  Field note: connect a laptop / phone only after the system has finished starting (about 30 s).
