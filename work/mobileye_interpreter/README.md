# Mobileye Interpreter

ESP-IDF 5.3 project for an ESP32-S3 and SN65HVD230/WCMCU-230 CAN transceiver.

Current bring-up implementation:

- ESP32-S3 TWAI controller in listen-only mode.
- Classic CAN at 500 kbit/s.
- Standard 11-bit frames.
- Caches CAN IDs `0x700`, `0x760`, `0x610`, `0x620`, and `0x630`.
- Prints the current snapshot every 500 ms.
- Treats `0x700` and `0x760` as a pair.

Not implemented yet:

- Mobileye signal decoding.
- Legacy E0/E1/E7 output frame encoding.
- BLE peripheral and notifications.

## Wiring

| ESP32-S3 | WCMCU-230 |
| --- | --- |
| 3V3 | 3V3 |
| GND | GND |
| GPIO5 | CRX |
| 3V3 | CTX |

Connect `CANH` and `CANL` to the corresponding Mobileye CAN bus wires.
Check whether the module's on-board 120-ohm termination resistor should be removed.

## Build

Open an ESP-IDF 5.3 PowerShell and run:

```powershell
Set-Location .\work\mobileye_interpreter
idf.py set-target esp32s3
idf.py build
idf.py -p COM7 flash monitor
```

Replace `COM7` with the port assigned to the development board.
