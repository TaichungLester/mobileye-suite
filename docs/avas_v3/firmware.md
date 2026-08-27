# 韌體 — V3（喇叭 RS485 + 10 首輪播）

## 位置
build 在 **`C:\esp\avas_firmware_v3`**（ESP-IDF v5.3.1），由 v2 的 `C:\esp\avas_firmware` 複製改成。
v2（蜂鳴器版）保留在 `C:\esp\avas_firmware` 不動。

## 檔案結構（main/）
| 檔案 | 角色 |
|---|---|
| `main.c` | 啟動三個 task、建立 queue |
| `can_reader.c` | Task1：TWAI listen-only 讀車速（0x18FEBF0B，/256 km/h）|
| `avas_logic.c` | Task2：播放範圍判斷 + 10 首輪播 + 防抖 + watchdog |
| `aw_writer_rs485.c` | Task3：UART2 + DE 控制，自訂協議發幀給喇叭（取代 v2 的 buzzer_writer）|
| `config.h` | 所有可調參數 |

## 可調參數（config.h）
| 參數 | 現值 | 說明 |
|---|---|---|
| `AW_UART_TX_GPIO` | 17 | → RS485 模組 DI |
| `AW_UART_RX_GPIO` | 18 | 保留但實體不接；5V MAX13487 模組 TXD/RO 不可直入 ESP32 |
| `AW_RS485_DE_GPIO` | 16 | 保留但實體不接；MAX13487 模組自動切換方向 |
| `AW_UART_BAUD` | 9600 | S24FS 預設 9600 8N1 |
| `SPEED_START` | 1 | ≥ 此速度進入播放範圍 |
| `SPEED_MAX` | 10 | ≤ 此速度才播；> 此速度靜音 |
| `SPEED_MAX_HYST` | 2 | 上限遲滯（playing 時 > 12 才停）|
| `STOP_DEBOUNCE_MS` | 500 | 離範圍維持多久才靜音；車速=0 持續此時間才算真的停車 |
| `NUM_TRACKS` | 10 | AW001~AW010 輪播 |
| `AW_VOLUME` | 5 | 0~28；桌面測試 5，**上車改 15 左右** |
| `VEHICLE_SPEED_CAN_ID` | 0x18FEBF0B | J1939 PGN65215，/256 km/h |
| `VEHICLE_CAN_DEBUG_NORMAL_MODE`（can_reader.c 第27行）| 0 | **量產必須 0**（listen-only）；**桌面用單一 CAN 源測試時改 1**（讓 ESP32 ACK，避免對端 bus-off）|

## 核心邏輯（avas_logic.c）
```
每 100ms：
  讀車速 → watchdog(3s無訊號→視同0)
  in_range = SPEED_START ≤ 車速 ≤ (playing? SPEED_MAX+HYST : SPEED_MAX)
  want_play = in_range 或 (剛離開範圍 < STOP_DEBOUNCE_MS)   # 防抖
  若 車速=0 持續 STOP_DEBOUNCE_MS → pending_advance=true     # 真的停車
  若 want_play:
     由靜音→播 時，若 pending_advance → track 換下一首(10→1)
     cmd = 播 AW00<track>
  否則: cmd = 靜音
  只在 audio_id 變化時送命令（循環模式重送同首會從頭重播=爆音，故不重送）
```

## 編譯 / 燒錄
```powershell
$env:IDF_TOOLS_PATH = 'C:\Espressif'
& 'C:\Espressif\frameworks\esp-idf-v5.3.1\export.ps1'
cd C:\esp\avas_firmware_v3
idf.py build
idf.py -p COMx flash monitor    # COMx 換實際序列埠（ESP32 那個 CH343）
```

## 桌面「讀 CAN 訊號」測試步驟
1. **can_reader.c 第27行 `VEHICLE_CAN_DEBUG_NORMAL_MODE` 改 1**（單一 CAN 源桌測，讓 ESP32 ACK）→ 重編譯燒錄。
2. 接線：CAN 源(USBCAN-II/CANable) CANH/L ↔ SN65HVD230 CANH/L（必要時加 120Ω）；TTL485-V2.0/MAX13487 模組 + 喇叭接好（VCC=5V、GPIO17→模組 RXD、模組 TXD 與 GPIO16 不接、A/B→白/蓝、全共地、喇叭 24V、Type-C 拔掉）。
3. 跑模擬器 `../avas_project_handoff/tools/xpt75e3_simulator*.py` 廣播 0x18FEBF0B 車速（250k）。
4. 在模擬器把車速調 0→5（→播 AW001）→0（停）→5（→AW002）→… 驗證：
   - 1~10 才播、>10 靜音、停車靜音
   - 每次停車再起步換下一首
   - monitor 印 `車速: N km/h`、`→ 播 AWxxx`、`停車後起步 → 換首`
5. **測完上車前，第27行務必改回 0（listen-only，車輛安全保證）**，重編譯燒錄。

## 狀態
2026-06-24：V3 已編譯通過（avas_firmware.bin，Flash 用量約 25%）。
