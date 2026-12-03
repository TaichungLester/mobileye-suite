# AVAS 韌體 - ESP32-S3

低速行人警示系統的 ESP32-S3 韌體骨架。

## 功能

- 從車輛 CAN 讀取車速（listen-only，不影響車輛電氣）
- 依車速決定音效與音量（3 段切換 + 音量線性）
- 透過私有 CAN bus 控制 AW-S24FS-P 警示主機

## 適用環境

- 車輛：徐工 XPT75E3 偏頭式電動牽引車
- MCU：ESP32-S3-DevKitC-1（N8R8，含 8MB PSRAM）
- 警示主機：AW-S24FS-P（艾智威，AW-CAN 協議）
- CAN PHY：SN65HVD230（車輛側）+ MCP2515（AW 側）

## 專案結構

```
avas_firmware/
├── CMakeLists.txt
├── sdkconfig.defaults
├── README.md
└── main/
    ├── CMakeLists.txt
    ├── config.h           ← 所有可調參數集中於此
    ├── main.c             ← Entry point + 系統初始化
    ├── can_reader.c/.h    ← Task 1: 車輛 CAN listen-only
    ├── avas_logic.c/.h    ← Task 2: 核心邏輯
    └── aw_writer.c/.h     ← Task 3: AW CAN writer
```

## 編譯

需先安裝 ESP-IDF v5.0 以上：

```bash
. $HOME/esp/esp-idf/export.sh
cd avas_firmware
idf.py set-target esp32s3
idf.py build
idf.py -p /dev/ttyUSB0 flash monitor
```

## 待補（PoC → 量產前）

- [ ] MCP2515 SPI 驅動整合（推薦用 nopnop2002/esp-idf-mcp2515）
- [ ] NVS 參數持久化（目前用 #define，重燒韌體才能改）
- [ ] WiFi AP 現場調校網頁（給碼頭實車微調用）
- [ ] 倒車訊號處理（待整車廠提供倒車 CAN ID）
- [ ] 故障 LED 指示（一閃 = CAN 異常，兩閃 = AW 失敗）

## 桌面測試流程

1. 不接 MCP2515，先單跑 Task 1 + Task 2，確認車輛 CAN 解析正確
2. 接 USB-CAN 工具模擬車輛端，發送 ID=0x186 訊息
3. 透過 ESP-IDF monitor 看序列輸出，確認車速解析正確
4. 加入 MCP2515，把 Task 3 串起來
5. 接 AW-S24FS-P 樣品，確認音效正確切換

## 實車前必驗

- [ ] CAN listen-only 模式確認生效（用示波器看 ESP32 不會在車輛 bus 上拉訊號）
- [ ] Watchdog 測試（拔車輛 CAN 線，看是否 3 秒後自動靜音）
- [ ] 連續 30 分鐘運行測試
- [ ] 24V 突波保護測試（用車載電源做 ISO 7637-2 突波模擬）

## 版本

V1.0 - 2026/05 初版
