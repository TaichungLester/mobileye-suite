# Bench test: RAC-700 vehicle message, 2026-10-01

Board: Waveshare ESP32-S3-CAN-2CH running `esp32_vehicle`, configured for the RAC-700.
CAN1 on the Junction Box CAN-A with a MOIS fisheye on a Slave port. CAN2 on a GCAN USBCAN-II simulating the vehicle.
Not yet tested on a real RAC-700 bus.

## RAC-700 vehicle message

Source: "RAC CAN Message for Moblieye 0521.xlsx" (RAC-700, 2018, electric bus). The RAC-750 sheet uses the same message
at 500 kbps.

- Bus: **250 kbps**, 29-bit ID **0x0CFF0C22**.
- D0 wipers, D1 right blinker, D2 left blinker, D3 high beam, D4 low beam, D5 brake: 0x00 off, 0xFF on.
- D6-D7: speed, little-endian, x0.01 km/h (10 km/h = E8 03).
- The firmware uses only the speed and the two blinkers (0x760 byte0: 0x04 right, 0x02 left).

## Board configuration

Kuga profile cleared and CAN2 forced to 250 kbps, both saved in NVS:

```
P 0
C 250 16
```

For a 500 kbps RAC-750 send `C 500 16` (or `C auto`) first.

## Result

GCAN sending 0x0CFF0C22 every 100 ms at 250 kbps, CAN2 in bench ACK mode (`A 1`) because the GCAN was the only other
node on CAN2.

| GCAN sends | Decoded by the board | Sent to the JB in 0x760 |
|---|---|---|
| 12 km/h + right blinker | 12.0 km/h, right | 12 km/h, byte0 0x04 |
| 25 km/h + left blinker | 25.0 km/h, left | 25 km/h, byte0 0x02 |
| 8 km/h + brake | 8.0 km/h, brake ignored | 8 km/h, byte0 0x00 |
| GCAN stopped | stale after 500 ms | 0 km/h |

- Status after the first speed frame: `src:"RAC"`, `fresh:1`, `filtered:1` (hardware filter on 0x0CFF0C22 only).
- JB 0x123 stayed healthy (`jbOk:1`) throughout.
- CAN2 was returned to listen-only (`A 0`, also the default after every reboot) before the board left the bench.

## Installing on the RAC-700

1. CAN1 120 R jumper **on** (the JB has no termination). CAN2 120 R jumper **off** (the vehicle bus is terminated).
2. CAN2 stays listen-only; it never ACKs or transmits on the vehicle bus.
3. Power the kit before the JB. If the JB reports `C1 01` (side unit not acknowledged), cycle the JB power with the kit on.
4. On the first drive check `?`: `src:"RAC"`, `fresh:1`, `filtered:1`, `out.speed` following the dashboard
   (expect the dashboard a few % higher).
