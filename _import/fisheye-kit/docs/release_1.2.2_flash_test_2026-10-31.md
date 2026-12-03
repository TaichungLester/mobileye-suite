# Release 1.2.2 flashing test, 2026-10-31

Kit: `release/` at tag `v1.2.2` (commit 9d27bfb): `esp32_vehicle_v1.2.2_merged.bin`
(SHA-256 `00a6af1ccfa046c094742365e235b0921586e112391ef807b4fc1ec2da3c5adb`), `esptool.exe`,
`factory_flash.ps1` / `.bat`, operator guide `量產燒錄說明.md`.
Board: ESP32-S3-CAN-2CH, MAC b8:1f:3f:d1:dd:20, LSM6DSO fitted (the Kuga / ME8 test board).

## Image check before release

| Check | Result |
|---|---|
| Size | 4 194 304 bytes (full 4 MB flash image) |
| Bootloader at 0x0, app at 0x10000 | magic 0xE9 at both |
| NVS area 0x9000-0xE000 | all 0xFF (flashing clears all settings) |
| Version string | contains "1.2.2" |
| Built after the last source change | yes (source 09:10, image 09:13) |

## Steps

1. A first `factory_flash.bat -Profile kuga -NoFlash` run failed with "模組沒有回應": the board had just been put in
   download mode (BOOT + RESET), so no firmware was running. Expected, not a script fault.
2. Flashed the release image exactly as the script does:
   `esptool --chip esp32s3 --baud 921600 --before no_reset --after no_reset write_flash 0x0 esp32_vehicle_v1.2.2_merged.bin`
   -> 4 194 304 bytes in 11.8 s, hash of data verified.
3. RESET, then `factory_flash.bat -Profile kuga -NoFlash` (Kuga profile to keep the board's test role):

```
模組已開機 (COM43)。
寫入車型設定 (kuga)...
  [OK]   韌體版本 1.2.2
  [OK]   車輛 CAN 晶片 (CAN2)
  [OK]   車輛 CAN 500 kbps 固定
  [OK]   車輛 CAN 只聽模式
  [OK]   鏡頭清單 0x09
  [OK]   陀螺儀 LSM6DSO 偵測到 (自動判斷)
  ######  PASS  ######
```

`factory_log.csv`: `2026-10-31 09:42:50,,COM43,kuga,1.2.2,PASS,gyro=yes`

## Result

The 1.2.2 release image flashes and the factory script configures and verifies it. The board is back in its Kuga
test configuration (500 kbps, custom speed message 0x202, camera set 0x09). For a RAC-700 board run the script without
`-Profile kuga`. The operator flow with the flash step inside the script (BOOT + RESET, Enter, RESET, Enter) is the same
as in v1.0.0 and was verified on 2026-10-06; only the image and the expected version changed.
