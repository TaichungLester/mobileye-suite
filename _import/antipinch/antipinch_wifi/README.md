# 二代防夾 Wi-Fi 閘道 antipinch_wifi 1.0.0

從 Mobileye 轉譯器（mobileye-interpreter 程式庫 `work/mobileye_wifi` 0.5.4，commit b55c58d）分出來的獨立韌體：讀二代防夾 CAN，以 adas.v2 上傳到 CSBus、斗立兩站。上傳、後台回覆、心跳、BOOT 設定熱點、區網管理、簽章遠端 OTA 全部沿用轉譯器。

- JSON 格式與待斗立確認事項：[斗立_防夾JSON格式_1.0.0.md](斗立_防夾JSON格式_1.0.0.md)
- 硬體：Waveshare ESP32-S3-RS485-CAN（16 MB Flash、8 MB PSRAM），與轉譯器同一款板子

## 與轉譯器的差異

| 項目 | mobileye_wifi | antipinch_wifi |
|---|---|---|
| CAN | 500k，標準 ID 0x700 等，正常模式 | **250k，只收 29-bit 0x18FFA1D9，只聽模式** |
| 事件 | FCW、HMW、PDZ…、急加減速 | **ANTIPINCH_FAULT**（持續型＋fault_bits） |
| sample | 車速、跟車… | antipinch_online、antipinch_fault、fault_bits |
| 心跳 | can_received、mobileye_error_code | can_received、can_frames、counter_skips |
| GYRO 診斷、駕駛行為 | 有 | 移除 |
| 韌體專案名 | mobileye_wifi | **antipinch_wifi**（OTA 互相拒收） |
| 版本 | 0.5.4 | 1.0.0 |

設定 NVS、網頁、管理密碼、遠端 OTA 狀態的格式與轉譯器相同，OTA 公鑰也相同（同一把簽章私鑰，依 MAC 簽章）。

**與轉譯器同步**：上傳（`cloud.c`、`live_buffer.h`）、網路與管理（`network.c`、`admin_*`）、OTA（`remote_ota*`、`web_ota*`、`ota_policy.h`）是從轉譯器複製來的，兩邊不會自動同步。轉譯器修了這些檔案的 bug，要手動比對帶過來。

## 防夾判斷

- 鏡頭失效：Byte 1 Bit 2（`data[0] & 0x02`）
- Counter：Byte 7 Bit 1～4（`data[6] & 0x0F`），連續 5 包不變 → 程式停擺；跳號 → `counter_skips` +1
- 1.5 秒沒收到 → 過期，進行中的事件以 data_lost 結束
- 程式：`main/event_engine.c`、`main/compact_json.h`；測試：`tests/test_antipinch.c`

## 只聽模式注意

閘道不回 ACK。車上防夾那段 CAN 一定要有其他節點回 ACK。桌上只有防夾 + 閘道時，防夾會一直重送；桌測請另接 CAN 分析儀（會回 ACK），或暫時把 `app_main.c` 的 `TWAI_MODE_LISTEN_ONLY` 改成 `TWAI_MODE_NORMAL`。防夾本身沒有終端電阻，靠電巴車身 CAN；上車時板子的 120Ω 跳線不要接。

## 編譯與燒錄

ESP-IDF 不適合中文路徑，編譯在 `D:\esp\antipinch_wifi`（從本資料夾同步）：

```powershell
robocopy "D:\Users\user\OneDrive\文件\防夾閘道\antipinch_wifi" D:\esp\antipinch_wifi /E /XD build tests
. C:\Espressif\frameworks\esp-idf-v5.3.1\export.ps1
Set-Location D:\esp\antipinch_wifi
idf.py build
idf.py -p COM5 flash monitor
```

- 出廠 Wi-Fi 放在 `main/wifi_defaults_private.h`（不進 Git），格式見 `.example`。
- 首次燒錄要 USB 連 bootloader 一起寫；之後可用網頁 OTA 或簽章遠端 OTA。

主機測試（Visual Studio 2022）：`tests\run_tests.cmd`

## 序列埠偵錯

`app_main.c` 的 `ANTIPINCH_LOG_FRAMES 1`（現場測試用）：內容有變化就印，另每秒印一包。

```
I antipinch: 18FFA1D9 02 00 00 00 00 00 0B 00 fault=1 stuck=0 cnt=11 skip=0 frames=200 *changed
I antipinch: heartbeat: can=1 fault_bits=1 frames=6000 skip=0 RAM pending=1/1
```

正式發行前改成 0。
