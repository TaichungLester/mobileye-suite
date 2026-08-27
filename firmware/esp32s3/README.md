# Mobileye Interpreter for Waveshare ESP32-S3-RS485-CAN

ESP-IDF 5.5 firmware for Mobileye CAN decoding and AT35 V3.7a event
interpretation. It provides BLE live data and file transfer, flash-backed event
logging, a PCF85063 RTC, and a raw-CAN memory ring.

## Implemented behavior

- CAN: 11-bit, 500 kbit/s, IDs `0x700`, `0x760`, `0x610`, `0x620`, `0x630`.
- AT35 profiles:
  - V1: H3, F4, L3, L4, U1, U2, B1-B6, SYS.
  - V3.7a: V1 plus H2, H4, H5, F1-F3, S1-S2, L1-L2.
  - H1 is not generated because neither supplied workbook defines its rule.
- BLE device name: `Mobileye-Interpreter`; default application PIN: `630630`.
- BLE commands: `AUTH`, `TIME`, `SET VEHICLE`, `INFO`, `LIST`, `GET`, `RAW`,
  `LIVE ON`, and `LIVE OFF`.
- Alarm transitions are stored as daily CSV files and retained for 180 days.
- The raw-CAN ring retains the latest 1024 frames in RAM.
- B1/B2 identify the left camera, B3/B4 the right camera, and B5/B6 the
  front MOIS camera; the source is stored in the CSV `note` field.
- AT35 strings are also printed to the USB serial monitor.
- Boot-time self-test covers `0x700`, `0x760`, `0x610`, `0x630` and representative
  H3/H4/F4/B1/B6 event generation.

## CAN wiring

| Function | Board connection / GPIO | Notes |
|---|---:|---|
| Mobileye CAN H/L | CAN H / CAN L terminal | Enable the 120 ohm jumper only if this board is at a bus end. |

## Build and flash

```text
idf.py set-target esp32s3
idf.py build
idf.py -p COMx flash monitor
```

The project expects a 16 MB flash ESP32-S3R8 version of the Waveshare module.
RS485/RS232 and the isolated one-channel speaker output remain later milestones.

## Thresholds taken from AT35 V3.7a

- H2: H3 within 5 s after an LDW.
- H4: `0 < HMW <= 1.4 s` continuously for 5 s.
- H5: `0 < HMW <= 1.0 s` continuously for 3 s.
- F1: FCW within 3 s of an absolute HMW change of at least 0.4 s.
- F2: FCW within 5 s after LDW.
- F3: FCW while `0 < HMW <= 1.4 s`.
- S1/S2: +8 / -10 km/h over an approximately 1 s sampling interval.
- L1: fifth LDW in 60 s at 20 km/h or higher.
- L2: third LDW without a turn signal in 120 s at 20 km/h or higher.

## Deployment checks

Build and COM14 flash verified with ESP-IDF 5.5.5. BLE advertising and the startup
decoder self-test were confirmed from the serial log. End-to-end CAN event tests
with EyeCAN are still required.
Before vehicle deployment, verify the exact Mobileye model/firmware, CAN bitrate,
bus termination and message layout against the actual installation.
