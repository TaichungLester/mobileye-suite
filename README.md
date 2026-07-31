# Mobileye Interpreter

Experimental ESP32-S3 firmware and host-side test tools for receiving selected
Mobileye Classic CAN frames.

## Repository layout

- `work/mobileye_interpreter`: ESP-IDF firmware.
- `work/mobileye_test_tools`: Python CAN-frame simulator and EyeCAN replay
  generator.

## Current status

The firmware currently:

- Runs the ESP32-S3 TWAI controller in listen-only mode at 500 kbit/s.
- Receives standard 11-bit CAN frames.
- Caches CAN IDs `0x700`, `0x760`, `0x610`, `0x620`, and `0x630`.
- Logs a snapshot every 500 ms.

Signal decoding, legacy output-frame encoding, and BLE notifications are not
implemented yet.

## Firmware build

Install ESP-IDF 5.3, open an ESP-IDF shell, and run:

```powershell
Set-Location .\work\mobileye_interpreter
idf.py set-target esp32s3
idf.py build
```

See [the firmware documentation](work/mobileye_interpreter/README.md) for
wiring and flashing details.

## Test tools

The dry-run backend requires Python 3.10 or newer and no third-party packages:

```powershell
python .\work\mobileye_test_tools\mobileye_interpreter_tester.py `
  --backend dry-run `
  --mode fixed `
  --event fcw `
  --duration 1
```

See [the tester documentation](work/mobileye_test_tools/README.md) for EyeCAN
and Guangcheng USBCAN-II usage.

## Safety

This is experimental software. Validate CAN wiring, termination, voltage
levels, and message behavior on a bench setup before connecting it to a
vehicle. The firmware uses listen-only mode and is not intended to control
vehicle systems.

## License

No open-source license has been granted yet. The source is publicly visible,
but all rights remain reserved unless a license is added later.
