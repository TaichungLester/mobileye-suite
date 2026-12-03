# Production flashing trial, 2026-10-06

Kit: `release/` (firmware `esp32_vehicle` v1.0.0, `factory_flash.bat` / `factory_flash.ps1`), profile `rac700`.
Board: new Waveshare ESP32-S3-CAN-2CH, MAC b8:1f:3f:d1:de:7c, delivered with the Waveshare demo firmware.
Only USB connected (no JB, no vehicle CAN).

## Run 1: operator run of the original script (commit 68e05c2, tag v1.0.0)

| Step | Result |
|---|---|
| BOOT + RESET, flash merged image on COM8 | OK, hash verified, ~1 min |
| RESET, find the board, read status | **FAIL: "模組沒有回應"** |

Root causes:

1. After RESET the board re-enumerates with a new COM number (download mode COM8 -> running firmware COM17).
2. Main cause: the firmware's USB CDC (TinyUSB, USB-OTG mode) only sends while the host asserts **DTR**. The script
   opened the port with DTR off, so even on COM17 no status line came back. pySerial asserts DTR by default, which is
   why manual checks from Python worked.

The firmware itself was fine: read from Python on COM17 it reported `fw 1.0.0`, CAN2 chip present, empty settings.

## Fix (commit 2ec245c)

- After RESET, query every Espressif (VID 303A) COM port for a status line for up to 25 s and keep the one that answers.
- Open the port with DTR on.
- Port lookup via registry + present COM list (about 50 ms instead of 3.5 s through WMI).

## Run 2: fixed script, configure + verify (`factory_flash.bat -NoFlash`) on the same board

```
模組已開機 (COM17)。
寫入車型設定 (rac700)...
  [OK]   韌體版本 1.0.0
  [OK]   車輛 CAN 晶片 (CAN2)
  [OK]   車輛 CAN 250 kbps 固定
  [OK]   車輛 CAN 只聽模式
  [OK]   鏡頭清單 0x09
  [OK]   自訂車速訊息關閉
  ######  PASS  ######
```

## Status

- Flashing step: verified (run 1). Configure + verify step: verified (run 2).
- Not yet done: one complete operator run of the fixed script from flash to PASS on a new board.
- Production must use the `release/` folder from the latest `main` (the `v1.0.0` tag still has the original script;
  the firmware image is unchanged).
- This board (MAC b8:1f:3f:d1:de:7c) is flashed with v1.0.0 and configured for the RAC-700, ready for installation.
