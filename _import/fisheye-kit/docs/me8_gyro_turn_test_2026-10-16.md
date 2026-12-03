# ME8 gyro / turning test, 2026-10-16

Setup: ME8 as master on the JB CAN-A with a MOIS; ESP32-S3-CAN-2CH (`esp32_vehicle` 1.0.0) on CAN-A, auto-yielded to
listen-only. In-vehicle test: standstill ~60 s, left turn ~90 deg, right turn ~90 deg, at 0-5 km/h.
Raw log: `ME6/me8_gyro_rotation.log` (not in this repository).

## 0x703 (ME8 gyro), ~210 ms period

- byte0 = 0x88 on the ME8 (the ME6 sent 0x80; bit7 = gyro available).
- bytes 1-2: **yaw**, signed 16-bit big-endian, x(-0.00875) deg/s -> **positive = left (counter-clockwise from above)**.
- bytes 3-4 roll, bytes 5-6 pitch, same scale; both stayed within +-3 deg/s during the turns.
- Standstill: yaw within +-0.04 deg/s, so the ME8 outputs a bias-compensated rate.

| Turn | Integrated yaw | Peak |
|---|---|---|
| Left | +88.1 deg | +19.5 deg/s |
| Right | -89.6 deg | -19.8 deg/s |

The integrals match the ~90 deg turns, which confirms the axis, the 0.00875 deg/s scale and the sign.

## 0x760 also carries the yaw, and the MOIS uses it

- 0x760 byte1 = **0xEF** on the ME8 (bit6 "gyro available" set). The kit and the ME6 sent 0xAF (bit6 clear).
- 0x760 bytes 5-6 = **-(0x703 yaw raw)**, signed 16-bit big-endian (fit k = -0.994, correlation 0.993), i.e.
  bytes 5-6 x 0.00875 = yaw in deg/s, positive = left.
- The MOIS echoes these bytes in its 0x663 bytes 5-6, so the side unit reads the turn rate from 0x760.
- 0x760 byte0 carried the vehicle blinkers during the turns (0x42/0x43 left, 0x44/0x45 right).
- 0x760 byte4 changes constantly (10-136) and does not follow the yaw; purpose unknown.

## What the kit must send to give the side units a real turn rate

- 0x760 byte1 bit6 = 1 (0xEF) and bytes 5-6 = yaw / 0.00875 (left positive).
- 0x703 bytes 1-2 = -(yaw / 0.00875), roll and pitch likewise.
- A real gyro is needed for this (the RAC-700 message has no steering or wheel-speed data). Its bias must be
  re-zeroed while the vehicle is stopped (vehicle speed 0 from CAN2), because the ME8 outputs a bias-free rate.
- How the side unit turns the yaw rate into a warning (thresholds, use with speed) is internal to Mobileye and not
  visible on the bus.
