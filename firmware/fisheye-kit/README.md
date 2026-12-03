# Mobileye Shield+ / Fisheye master emulator & field-test kit

ESP32-S3 firmware that lets Mobileye Fisheye side units (MOIS/BSIS) run on the Junction Box
CAN-A bus **without an ME6/ME8 master**, plus a Wi-Fi field-test kit that fakes vehicle speed,
yaw rate and display alerts for stationary bench/road-side checks.

Reverse-engineered on the bench (Sep 2026). Nothing here comes from Mobileye documentation;
the internal CAN-A behaviour was learned from captures of a working ME6 + JB + MOIS system.

## What was found

| Sender | IDs | Notes |
|---|---|---|
| Junction Box | 0x110, 0x122, 0x123, 0x124, 0x7AC | 0x123 = per-unit status, gyro check, connected-unit mask |
| Master (ME6/ME8) | 0x700, 0x760, 0x703 (+0x400-0x412, 0x727, 0x737/8, 0x766-0x76F) | only 0x700 + 0x760 + 0x703 are required |
| MOIS side unit | 0x630, 0x631, 0x663, 0x440-0x445 | 27 ms period |

Minimal master emulation proven on the bench: send `0x700`, `0x760` (speed in byte2, unit mask in byte7)
and `0x703` (gyro, must carry realistic varying values) every 74 ms. The JB then reports the
same healthy status as with a real master and the side unit works normally. The side unit must sit on
a JB **Slave** port (it never transmits on the Master port).

## Folders

- `esp32_kit/` – **field-test kit** (recommended). Auto-yields while a real master is present, takes over
  1 s after the master is unplugged, learns the unit mask from the JB, default speed 8 km/h.
  Wi-Fi AP `MobileyeKit` / `mobileye`, UI at http://192.168.4.1: speed, left/right turn (yaw),
  display tests (0x1FF), 0x630 tests.
- `esp32_vehicle/` – **production firmware for the vehicle** (ESP32-S3-CAN-2CH). No Wi-Fi. CAN1 = master to the JB,
  CAN2 = vehicle speed + blinkers (listen-only). Stale vehicle speed -> 0 km/h. USB serial test interface
  (`?` JSON status, `T` test speed, `B` test blinker, `D` display test; every test expires after 120 s), usable from an
  Android phone with a USB-C OTG cable and a serial-terminal app.
- `release/` – **mass-production kit** for `esp32_vehicle` v1.2.2: merged flash image + SHA-256, esptool.exe,
  `factory_flash.bat` / `factory_flash.ps1` (flash, write the vehicle profile, verify, log to `factory_log.csv`;
  no Python needed) and the operator guide `量產燒錄說明.md`.
- `esp32_canbridge/` – single-CAN sniffer + emulator with serial commands (bench tool).
- `esp32_canbridge2/` – dual-CAN version for Waveshare ESP32-S3-CAN-2CH: CAN1 = JB CAN-A,
  CAN2 (XL2515) reads the vehicle CAN (RAC-700 message 0x0CFF0C22) for real speed.
- `tools/fisheye/build_me6_frames.py` – parses a CAN log of a real master and regenerates `shared/me6_frames.h` and copies it into each sketch (`tools/fisheye/sync_me6_frames.py`)
  (burst table + recorded gyro sequence). `tools/fisheye/me6_replay.py` – python-can replay for PC + USB-CAN.
- `tools/fisheye/can_logger.py` – PC-side logger / live table for the serial sniffer output.

## Side display command 0x1FF (measured on the bench)

byte0 = display A on JB Port A (left, the one that also shows the MOIS/corner DZ), byte1 = display B on JB Port B (right), same bit layout. The JB keeps the last 0x1FF it received, so the kit sends 0x1FF continuously (zeros = no alert).

| bit | value | icon |
|---|---|---|
| 1 | 0x02 | yellow vehicle |
| 2 | 0x04 | yellow pedestrian (danger zone) |
| 3 | 0x08 | red vehicle |
| 5 | 0x20 | eye (low visibility) |
| 6 | 0x40 | red pedestrian (PCW) |
| 7 | 0x80 | ER, blinking |

## Junction Box rules learned on the bench

1. The JB must **boot into a running master stream** (0x760 with the full unit mask in byte7). If it boots
   without a master, or with an incomplete mask, it latches that until the next power cycle.
   Field procedure: vehicle on (ME8 present) -> plug the kit into CAN-A -> unplug ME8. If the vehicle was
   powered up with ME8 already removed, cycle IGN once with the kit powered.
2. The unit mask must never shrink: side units reboot slower than the JB, so the kit keeps every slot ever heard.
3. 0x1FF must only be sent while a display test is active (plus 1.5 s of zeros to clear). A JB that boots while
   0x1FF is on the bus does not recognise the master.

## Error codes (0x700 byte3 from the master, 0x610-0x650 byte3 from the side units, 0x123 bytes0-5 in the JB)

Bit0 = error inactive (1 = no error, 0 = error active). Bits1-7 = error code, **read as two hex digits**: that is the
number the display shows. Example verified on a display: ME8 0x700 byte3 = 0x40 -> code 0x20 -> **Er-20** (no vehicle
CAN / speed). The value tables in Shield_Plus_Connect.dbc list the codes as decimal numbers; follow the hex reading.

## Hardware

Waveshare ESP32-S3-RS485-CAN or ESP32-S3-CAN-2CH. CAN1 = native TWAI, TX GPIO15 / RX GPIO16, 500 kbps,
wired to the JB CAN-A port. **Put the CAN1 120 R jumper ON**: the JB has no internal termination, and without
it the CAN-A bus does not work at all (kit and JB both see nothing).

ESP32-S3-CAN-2CH: CAN2 (XL2515) goes to the vehicle CAN, listen-only. On the vehicle the other ECUs provide ACKs and
termination. On the bench with only a USB-CAN tool on CAN2, enable the CAN2 120 R jumper (or the tool's own) and turn on
"bench ACK" (web UI or serial `A 1`), otherwise the tool gets no ACK and retransmits the same frame forever.
`tools/fisheye/gcan_vehicle_sim.py` sends RAC-700 / J1939 CCVS / WSI speed from a GCAN USBCAN-II (RAC-700 bus = 250 kbps).

## Build / flash

```bash
arduino-cli compile --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default esp32_kit
arduino-cli upload  --fqbn esp32:esp32:esp32s3:CDCOnBoot=cdc,USBMode=default -p COMx esp32_kit
```

Use **USBMode=default (USB-OTG)**. The USB-Serial-JTAG (`hwcdc`) mode stopped answering the host on
this board. If the port is ever wedged: hold BOOT, tap RESET, flash with
`esptool --before no_reset write_flash 0x10000 <app.bin>`, then tap RESET.
`esp32_canbridge2` needs the `autowp-mcp2515` library.

Captured logs and the Mobileye/vehicle documents are intentionally not part of this repository.
