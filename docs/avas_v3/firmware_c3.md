# 韌體 — V3 ESP32-C3 版

> S3 版：`C:\esp\avas_firmware_v3`（現行、驗證過、量產主線）
> C3 版：`C:\esp\avas_firmware_v3_c3`（本檔說明，新增於 2026-07-22，等驗證）
>
> 兩份平行存在，S3 完全沒動，可獨立編譯燒錄。

---

## 1. 為什麼有 C3 版

**成本**：ESP32-C3 SuperMini 模組 NT$ 60-100，比 S3 DevKitC-1 便宜 3~5 倍。V3 workload 很輕（單 CAN 讀 + 一路 UART 送 RS485），S3 的雙核 / PSRAM / 45 GPIO 完全用不到，C3 剛好。

**體積**：C3 SuperMini 22×18mm，塞進 GAINTA G108 塑膠盒後還多出很多空間。

---

## 2. S3 vs C3 差異一覽

| 項目 | S3 版 | C3 版 | 為什麼改 |
|---|---|---|---|
| Target | esp32s3 | **esp32c3** | 換晶片 |
| UART port | UART_NUM_2 | **UART_NUM_1** | C3 只有 UART0/1 |
| CAN RX/TX GPIO | 4 / 5 | **4 / 5**（不變）| C3 這兩腳可用 |
| RS485 TX（→ 模組 DI）| GPIO 17 | **GPIO 6** | C3 沒有 GPIO 17（Flash 保留腳）|
| RS485 RX（不接）| GPIO 18 | **GPIO 7** | 同上 |
| RS485 DE（不接）| GPIO 16 | **GPIO 10** | 同上 |
| 狀態 LED | GPIO 15 | **GPIO 20** | C3 沒有 GPIO 15 |
| Flash size | 8MB | **4MB** | C3 SuperMini 常見 4MB |
| USB 燒錄驅動 | CH343 | **原生 USB Serial/JTAG** | C3 內建，不用裝驅動 |

其餘（TWAI API、RS485 協議、avas_logic 邏輯、config.h 邏輯參數如 SPEED_START / AW_VOLUME 等）完全相同。

---

## 3. C3 首次編譯 SOP

```powershell
$env:IDF_TOOLS_PATH = 'C:\Espressif'
& 'C:\Espressif\frameworks\esp-idf-v5.3.1\export.ps1'
cd C:\esp\avas_firmware_v3_c3

# 首次一定要跑（把從 S3 版帶過來的殘留 target 設定清掉）
idf.py set-target esp32c3
idf.py fullclean

# 首次編譯
idf.py build

# 燒錄 + monitor（COMx 換成 C3 SuperMini 插上後出現的埠）
idf.py -p COMx flash monitor
```

⚠️ **`set-target` + `fullclean` 只在首次做**。之後修改 code 只需 `idf.py build flash monitor`。

離開 monitor 用 **Ctrl+]**（不是 Ctrl+C）。

---

## 4. S3 首次編譯 SOP（如果要重灌 S3 環境）

```powershell
$env:IDF_TOOLS_PATH = 'C:\Espressif'
& 'C:\Espressif\frameworks\esp-idf-v5.3.1\export.ps1'
cd C:\esp\avas_firmware_v3

# 首次或換過 target 才需要
idf.py set-target esp32s3
idf.py fullclean

# 首次編譯
idf.py build

# 燒錄 + monitor（COMx 換實際序列埠，S3 DevKitC 是 CH343，要先裝驅動）
idf.py -p COMx flash monitor
```

已經跑過的 S3 資料夾**不用重跑** `set-target/fullclean`，只需 `idf.py build flash monitor`。

---

## 5. 找 COM 埠

```powershell
[System.IO.Ports.SerialPort]::getportnames()
```

- **S3 DevKitC**：通常兩個 COM（UART bridge + USB JTAG），CH343 driver 顯示 `CH343SER`
- **C3 SuperMini**：一個 COM（USB Serial/JTAG 原生），Windows 直接認得

---

## 6. C3 版修改的檔案位置

| 檔案 | 改動位置 | 內容 |
|---|---|---|
| `main/config.h` | GPIO 定義區塊 | 4 個 GPIO 重新指派 |
| `main/aw_writer_rs485.c` | line 29 附近 | `UART_NUM_2` → `UART_NUM_1` |
| `sdkconfig.defaults` | 頂部 3 行 | target 改 esp32c3、flash 改 4MB |
| `README.md` | 頂部 | 加註「這是 C3 版」說明 |

`can_reader.c` / `avas_logic.c` / 全部 header 未動。

---

## 7. 驗證 checklist（C3 桌測）

1. Build 過（`idf.py build` 無 error）
2. Flash 過（`idf.py flash` 完成，boot log 顯示 ESP32-C3）
3. Boot log 看到 `車輛 CAN 已啟動：listen-only, 250kbps`
4. 廣成 USBCAN + 模擬器發 0x18FEBF0B → monitor 印正確車速
5. 車速 5 km/h → 喇叭播 AW001（範圍內）
6. 車速 12 km/h → 靜音（超出範圍）
7. 停車 → 靜音、下次起步換首（V3 邏輯）

跑過再決定要不要切為量產主線。

---

## 版本

| 版本 | 日期 | 變更 |
|---|---|---|
| V3.0 (S3) | 2026-06-24 | S3 版，已編譯過（Flash ~25%）|
| V3.0 (C3) | 2026-07-22 | C3 版另存新資料夾，等驗證 |
