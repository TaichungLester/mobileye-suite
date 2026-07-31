# Mobileye Interpreter CAN Tester

This tool simulates the five Classic CAN frames used by the ESP32-S3
Mobileye interpreter:

- `0x700`: Mobileye warning state
- `0x760`: vehicle state and speed
- `0x610`: left side-camera warning
- `0x620`: right side-camera warning
- `0x630`: corner-camera warning

All frames use 11-bit standard identifiers at 500 kbit/s. `0x700` and
`0x760` are transmitted next to each other as one snapshot pair. Side-camera
frames remain independent.

## Installation

Python 3.10 or newer is sufficient. The EyeCAN and Guangcheng backends do not
require `python-can`.

## Dry-run

```powershell
python .\work\mobileye_test_tools\mobileye_interpreter_tester.py `
  --backend dry-run `
  --mode fixed `
  --event fcw `
  --duration 1
```

## EyeCAN

Generate an EyeCAN replay file without opening hardware:

```powershell
python .\mobileye_interpreter_tester.py `
  --backend eyecan `
  --mode sequence `
  --generate-only
```

Generate the file and start `EyeCANWrite.exe`:

```powershell
python .\mobileye_interpreter_tester.py `
  --backend eyecan `
  --mode sequence
```

By default, the generated file is written next to the test script:

```text
work\mobileye_test_tools\generated_mobileye_test.txt
```

## Guangcheng USBCAN-II

`ControlCAN64.dll` must be next to the Python script.

```powershell
python .\work\mobileye_test_tools\mobileye_interpreter_tester.py `
  --backend guangcheng `
  --mode sequence `
  --channel 0
```

## Events

Use `--mode fixed --event <name>`:

- `normal`
- `fcw`
- `ldw_left`
- `ldw_right`
- `ldw_both`
- `headway_06`
- `headway_09`
- `headway_14`
- `ped_dz_left`
- `pcw_left`
- `ped_dz_right`
- `pcw_right`
- `ped_dz_corner`
- `pcw_corner`
- `short_dlc`

Use `--mode dropout` to send normal CAN for 3 seconds, stop for 5 seconds,
and resume for 3 seconds.

## CAN acknowledgement during bench testing

If the only two nodes are the USB-CAN adapter and the interpreter, a fully
listen-only interpreter does not send an ACK. The transmitting adapter can
retransmit continuously or enter bus-off.

For a two-node bench test, either:

1. Add a third active CAN node; or
2. Temporarily connect VP230 `CTX` to ESP32-S3 `GPIO4` and run a test
   firmware in TWAI normal mode that never calls `twai_transmit()`.

Keep the 10-kohm pull-up from `CTX` to 3V3. After testing, return to
listen-only mode for the production firmware.

The complete, powered-off bus should measure approximately 60 ohms between
CANH and CANL.
