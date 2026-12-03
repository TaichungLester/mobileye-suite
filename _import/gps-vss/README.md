# GPS → 車速 for Mobileye 8

給沒有電子車速訊號的老車（2001 Hino 機械式貨卡）用 GPS 產生車速，送進 Mobileye 8。

- **MCU**：Waveshare ESP32-S3-RS485-CAN
- **GPS**：GEPRC GEP-M10（u-blox M10，UBX NAV-PVT 10 Hz）
- **主要輸出**：CAN 250 kbps，`0x0CFF0C22`（華德 RAC Mobileye profile 格式），D6–D7 = 車速 0.01 km/h/bit
- **備案輸出**：VSS 方波 5000 pulse/km（GPIO4 → 2N3904 開集極）
- 方向燈／煞車走 ME8 類比線

**狀態**：ME8 實車驗證通過（CAN 車速 20–120 km/h 一致、類比方向燈／煞車正常、GPS 實車行駛車速正常）。

## 快速開始
1. Arduino IDE / arduino-cli，Arduino-ESP32 3.3.x
2. FQBN：`esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M`
3. 開啟 `gps_vss/gps_vss.ino` 燒錄
4. Serial Monitor 115200（換行 Newline）：`stat`、`sat`、`sim <kmh>`、`gps`、`can 250|500`

## 接線重點
| | 板子 | 對方 |
|---|---|---|
| GPS TX / RX | J4-1 GPIO1 / J4-2 GPIO2 | GEP-M10 TX / RX |
| GPS 電源 | **P1-2 5V**、GND | GEP-M10 VCC / GND（勿接 J4 3V3） |
| CAN | 端子 H / L（120Ω 跳線插上） | ME8 CAN-H / CAN-L |

完整規格、腳位、驗證紀錄見 [HANDOFF.md](HANDOFF.md)。
