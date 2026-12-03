# AVAS 行人警示系統 - 專案總覽

> 從這份文件開始閱讀，5 分鐘理解整個專案。

---

## ⚠️ 重大變更（2026-06-04 實車測試後）

**發聲方案從「AW-S24FS-P CAN 喇叭」改為「市售 24V 倒車蜂鳴器」。**

- 起因：實車客戶反應 AW 警示音「聲音太小」，且要求單純、有車速就叫。
- 結果：拿掉整條 AW CAN（MCP2515 + 第二顆收發器 + AW 喇叭 + 120Ω 終端電阻 + 音檔/音量/速度分段），改成 **ESP32 GPIO → D4184 MOSFET 模組 → 24V 倒車蜂鳴器**，邏輯簡化為「車速 ≥ 1km/h 就響、停車靜音」。
- 電源：車輛**點菸器 24V** → 8–40V→5V 轉換器 給 ESP32/sensor；蜂鳴器走生 24V 經 D4184 切換。
- 韌體（C:\esp\avas_firmware）已改完並編譯通過：`buzzer_writer.c` 取代 `aw_writer.c`，移除 mcp2515 依賴。
- 仍保留：車輛 CAN listen-only 讀車速（SN65HVD230 + TWAI, 250kbps, 0x18FEBF0B）。

> 下方文件多數段落已同步；`hardware/carrier_pcb_spec.md`、`jlc_eda_bom.csv` 為舊「雙 CAN PCB 量產版」，已標註待重整。客戶端 `docs/` 規格單/報價單(.docx) 尚未更新（報價毛利也會變）。

---

## 1. 戰略層：在做什麼

**一句話**：為**徐工 XPT75E3 偏頭式電動牽引車**開發**低速行人警示系統（AVAS）**。

| 項目 | 內容 |
|---|---|
| 客戶 | 台灣某碼頭客戶 |
| 車型 | XCMG XPT75E3 純電 24V J1939 |
| 首批數量 | < 20 台 |
| 後續期望 | 年度 50~100 台 |
| 客戶風格 | 單純、要能用就好、不要複雜流程 |
| 建議售價 | 18,000 NTD（標準版）/ 25,000~30,000 NTD（含 Mobileye sensor 旗艦版）|
| 預期單套毛利 | 約 60~65% |

---

## 2. 架構層：怎麼做

### 2.1 系統架構（2026-06-04 更新為倒車蜂鳴器版）

```
[車輛 CAN bus]
    ↓
[Mobileye CAN sensor] ← 電氣隔離（使用者自行處理，不揭露細節）
    ↓
[Sensor 輸出乾淨 CAN] ← 對 ESP32 而言就是普通 CAN bus
    ↓
[ESP32-S3 + SN65HVD230 (TWAI)] ← listen-only, 250kbps（只讀車速）
    ↓ (邏輯運算：車速 ≥ 1km/h ?)
[ESP32 GPIO16] ──→ [D4184 MOSFET 模組 / HW-517，高觸發] ──→ 切換 24V
    ↓
[24V 倒車蜂鳴器] ← 自帶「滴~滴~滴~」震盪，105dB，25~35W
                   （跨接 1N4007/SS34 續流二極體）

電源：車輛點菸器 24V → 8–40V→5V 轉換器 → ESP32 / Mobileye sensor
      蜂鳴器走生 24V，由 D4184 切換
```

### 2.2 關鍵決策（2026-06-04 版）

| 決策項 | 結果 | 為什麼 |
|---|---|---|
| 發聲體 | 市售 24V 倒車蜂鳴器（105dB、25~35W、自帶滴滴聲） | 實車反應 AW 太小聲；客戶要單純、夠大聲 |
| 發聲邏輯 | 車速 ≥ 1km/h 就響、停車靜音（單一音，不分段、不調音量） | 客戶「有車速就叫」 |
| 驅動方式 | ESP32 GPIO16 → D4184 雙 MOS 模組（訊號 3.3~20V、高觸發） | 3.3V 直推、雙 MOS 餘裕大；`BUZZER_ACTIVE_HIGH=1` |
| 保護 | 蜂鳴器跨 1N4007/SS34 續流二極體（必備） | 擋斷電反衝、保護 MOSFET（安全件不可斷路失效） |
| 電源 | 車輛點菸器 24V + 8–40V→5V 轉換器 | 點菸器已內建保險絲/中心正極 → 省 TVS/防反接 |
| MCU | ESP32-S3-DevKitC-1（手頭現有，續用） | 只剩單路 CAN，S3 綽綽有餘；換 C3 價差不大不值得折騰 |
| 車輛訊號取得 | Mobileye CAN sensor | 完全電氣隔離（使用者已實測） |
| 車速 CAN ID | 0x18FEBF0B（J1939 PGN65215, 29-bit, bytes0-1 LE /256）；備援 0x186 | 2026-05-14 實車側錄交叉驗證一致 |
| 終端電阻 | **不需要**（listen-only 只監聽，車輛 bus 兩端本就有終端） | AW 那條 120Ω 已隨 AW 拿掉 |

> ❌ 已移除：MCP2515、第二顆 CAN 收發器、AW-S24FS-P、AW 端 120Ω、AW001/002/003 音檔、音量控制、低/中/高速分段。

### 2.3 不做的事（避免 over-engineering）

- ❌ 不做公路車 R138 認證
- ❌ 不做完整 CE/FCC 認證
- ❌ 不做 PCB 設計（全用模組板）
- ❌ 不做 OTA 韌體升級（首批不需要）
- ❌ 不做 IoT/雲端連線
- ❌ 不自製 PCB

---

## 3. 執行層：現在做到哪

### 3.1 已完成 ✅

#### 商務文件（在 docs/）
- 規格確認單 完整版 + 精簡版
- 報價單 完整版 + 精簡版
- 安裝指南（含 3 張示意圖）
- 給艾智威的詢問信草稿

#### 韌體（已實機驗證，2026/05/12）
- ESP32-S3 雙 CAN 架構**全鏈路驗證通過**
- 5 個檔案：main.c / config.h / can_reader / avas_logic / aw_writer
- 含 watchdog、遲滯、心跳機制
- **MCP2515 SPI 已整合** Microver-Electronics/mcp2515-esp32-idf 函式庫
- 函式庫的 125kbps 取樣點已修正為 87.5%（CANopen 標準）
- 桌面驗證：USBCAN-II 模擬車輛 0x186 + 接收 0x200，全部速度區間（0~50 km/h）通過

#### 工具（在 tools/）
- Python 模擬器（CANable 版）
- Python 模擬器（廣成 USBCAN-II 版）

### 3.2 進行中 🔄

- 採購倒車蜂鳴器版料件（D4184、24V 倒車蜂鳴器、8–40V→5V 轉換器、1N4007）
- 用手頭 ESP32-S3 組樣品、實機接蜂鳴器驗證（見 hardware/sample_wiring.md V2.0）
- 客戶端 docs/ 規格單、報價單(.docx) 待同步成倒車蜂鳴器版（報價毛利也會變）
- ~~等 AW-S24FS-P 樣品~~（已取消，改倒車蜂鳴器）

### 3.3 待辦 ⏳

完整 SOP 分階段（每階段預估時間 + 阻塞依賴）：

---

#### 階段 0~3：環境 + 韌體桌測 ✅ 完成於 2026/05/12

- ESP-IDF + ESP32-S3 環境
- 韌體 3 個 task（CAN reader / AVAS logic / AW writer）
- TWAI + SN65HVD230 雙 CAN 驗證
- MCP2515 SPI 整合 + 取樣點修正
- USBCAN-II 模擬完整 vehicle→AVAS→AW 鏈路

---

#### 階段 4：實機驗證（等樣品到貨，預估 1~2 週）

**4.1 AW-S24FS-P 樣品到貨後**
- [ ] 開箱確認規格（IP67、含電源線、含 CAN 線、有 USB 口可灌音檔）
- [ ] 用 USB 連電腦，把 `audio/AW001/AW002/AW003` 3 個 wav 灌進 NAND Flash
- [ ] 量 AW 在 1m 處的 dB（手機 app 也可），預期 90~100 dBA
- [ ] **預估時間**：1 天

**4.2 AW 改 250kbps（可選，配合 ESP32 端目前韌體）**
- [ ] 翻 AW 手冊 6.1.3，找波特率設定方法（RS232 / SD 卡 / 廠商軟體）
- [ ] 改成 250kbps
- [ ] 或保持 125kbps（韌體可隨時切回，CFG 取樣點已修正）
- [ ] **預估時間**：半天

**4.3 全鏈路桌測**
- [ ] 接線：USBCAN CAN2 拔掉，改接 AW H/L
- [ ] AW 接 24V 電源（獨立、不從 ESP32 USB 拉）
- [ ] 重燒韌體（速率配合 AW）
- [ ] 模擬車速 0/5/8/16 km/h，聽 AW 出聲、確認音檔/音量正確
- [ ] **預估時間**：1 天

**4.4 量產前韌體微調**
- [ ] `VEHICLE_CAN_DEBUG_NORMAL_MODE` 改回 **0**（listen-only 恢復）
- [ ] `CONFIG_LOG_DEFAULT_LEVEL_WARN`（可選，省 log 空間）
- [ ] 重燒一次驗證
- [ ] **預估時間**：1 小時

---

#### 階段 5：硬體量產（首批 20 台，預估 2~3 週）

**5.1 PCB 設計**（看 `hardware/carrier_pcb_spec.md`）
- [ ] 用嘉立創 EDA 畫 Schematic + PCB（~3 小時）
- [ ] 用 `hardware/jlc_eda_bom.csv` 對應元件
- [ ] 嘉立創 5pcs 打樣（~NT$500，3 天到）
- [ ] 第一片焊接 + 跑階段 3 桌測（確認 PCB 設計正確）
- [ ] **預估時間**：1 週

**5.2 零件採購**（看 `hardware/purchase_list.md`）
- [ ] 鋁壓鑄盒 ×25（多備 5 台）
- [ ] M12 接頭 ×100（4 個/台 × 25 台）
- [ ] DC-DC、保護元件、模組板 ×25 套
- [ ] 三防漆、不鏽鋼螺絲、號碼管、標籤
- [ ] **預估時間**：第 1~3 週分批到貨

**5.3 組裝 + 測試 SOP**
1. PCB 焊接元件（含 SMD + 端子排）
2. 跑 PCB 上電測試（量 5V 軌、3.3V、24V 突波）
3. 焊好 PCB → 噴三防漆 → 烤乾 24hr
4. 模組板插上去（ESP32 / SN65HVD230 / MCP2515 / DC-DC）
5. 燒韌體（用內建 UART 接口）
6. 接外殼線（M12 接頭內部接到 PCB 端子排）
7. 蓋外殼 + 矽膠墊片 + 鎖螺絲
8. 貼標籤 + 序號（S/N: 20260601, 20260602, ...）
9. **整機測試**：通 24V、跑 USBCAN 模擬 → 應該全部過階段 3
- **每台組裝時間**：1~1.5 小時，**首批 20 台預估 30~40 小時**

**5.4 客戶 demo（樣品階段）**
- [ ] 帶 **1 台已組裝的樣品 + 1 顆 AW 喇叭 + 短電源 / 短 CAN 線**
- [ ] 帶 `docs/AVAS_product_manual_v1.docx` 印 3 份
- [ ] 帶 `docs/AVAS報價單_精簡版.docx`
- [ ] 客戶現場通電 demo（不接車也能 demo 警示音）
- [ ] 蒐集客戶反饋 → 必要時調整

---

#### 階段 6：實車安裝（單台 2~3 小時）

詳見 `docs/AVAS安裝指南_v1.0.docx`：

1. 找停妥車輛、斷主開關電源
2. 找線：駕駛艙 24V 常電 / 鑰匙電 / 車輛 CAN bus
3. 安裝 Mobileye CAN sensor（電氣隔離）或 T-Tap
4. 接 J1 24V 電源
5. 接 J2 車輛 CAN
6. 安裝 AW 喇叭（車頭朝下 60°）
7. 接 J3 AW 線
8. 通電測試（紅燈亮、綠燈閃）
9. 低速路試（音檔切換正確）

---

#### 階段 7：客戶驗收（6 項通過標準）

| 項 | 標準 |
|---|---|
| 1 | 車速 ≥ 1 km/h → 蜂鳴器發「滴~滴~滴~」 |
| 2 | 車速回到 0 → 約 0.5 秒內靜音（停車防抖），watchdog 3 秒保險靜音 |
| 3 | 2m 處測量 ≥ 90 dBA（蜂鳴器標稱 105dB） |
| 4 | 倒車/前進皆會響（客戶已知此款音色與倒車相同，接受） |
| 5 | 24h 連續運行無異常 |

---

#### 階段 8（量產後 1~3 個月內）：擴增功能

- [ ] **NVS 參數持久化**：客戶不用重燒就能改速度切換點 / 音量
- [ ] **WiFi AP 配置網頁**：手機連 ESP32 熱點調參數
- [ ] **倒車訊號**：客戶若提出，加倒車警示音
- [ ] **故障 LED 細化**：1 閃 = CAN 異常、2 閃 = AW 失敗等

---

### 3.4 關鍵路徑摘要

```
今天 (5/12)：階段 3 完成 ✅
↓
等樣品（1~2 週）
↓
階段 4 實機驗證（1~2 週）
↓
階段 5 PCB + 量產（2~3 週）── 客戶 demo
↓
階段 6 實車安裝（1 天/台）
↓
階段 7 客戶驗收（首批交付）
↓
階段 8 量產後擴增（按客戶需求）
```

**樂觀 4~6 週，悲觀 8~10 週可交付首批 20 台。**

---

## 4. 資產層：檔案在哪

```
avas_project_handoff/
├── PROJECT.md                          ← 你正在讀的這份
│
├── docs/                               商務文件
│   ├── AVAS規格確認單_v1.0.docx         完整版（給大客戶）
│   ├── AVAS規格單_精簡版.docx           精簡版（給單純客戶）★ 推薦
│   ├── AVAS報價單_v1.0.docx             完整版報價單
│   ├── AVAS報價單_精簡版.docx           精簡版報價單 ★ 推薦
│   ├── AVAS安裝指南_v1.0.docx           給安裝人員看
│   ├── AVAS_product_manual_v1.docx     產品說明書（A4，給客戶帶走）★ 新增
│   ├── AVAS_product_manual_v1.md       說明書 markdown 原檔
│   ├── 圖1_整體系統示意圖.png
│   ├── 圖2_接線詳圖.png
│   └── 圖3_X1端子接點圖.png
│
├── hardware/                           ← 新增：硬體封裝相關
│   ├── carrier_pcb_spec.md             PCB 設計規格（給嘉立創 EDA）
│   ├── jlc_eda_bom.csv                 PCB BOM（含立創 LCSC 料號）
│   └── purchase_list.md                完整採購清單（蝦皮搜尋關鍵字 + BOM 成本）
│
├── firmware/                           ESP32-S3 韌體（已驗證）
│   ├── CMakeLists.txt
│   ├── sdkconfig.defaults              純英文（避免 Windows CP950 codec 問題）
│   ├── README.md
│   ├── main/
│   │   ├── CMakeLists.txt              REQUIRES driver, esp_timer, nvs_flash, mcp2515
│   │   ├── config.h                    所有可調參數集中在此
│   │   ├── main.c                      系統初始化 (speed_queue 長度=1!)
│   │   ├── can_reader.c/.h             Task 1: 讀車輛 CAN (含 NORMAL_MODE debug 開關)
│   │   ├── avas_logic.c/.h             Task 2: 核心邏輯
│   │   └── aw_writer.c/.h              Task 3: 控制 AW (MCP2515 SPI)
│   └── components/
│       └── mcp2515/                    Microver-Electronics MCP2515 函式庫
│           ├── mcp2515.c
│           ├── mcp2515.h               125kbps CFG 已改成 87.5% 取樣點
│           ├── can.h
│           └── CMakeLists.txt
│
├── tools/                              開發工具
│   ├── xpt75e3_simulator.py            CANable 版模擬器
│   ├── xpt75e3_simulator_README.md     模擬器使用說明
│   └── xpt75e3_simulator_guangcheng.py 廣成 USBCAN-II 版
│
└── assets/                             採購清單與外部資源說明
    ├── PURCHASE_LIST.md                完整採購清單
    └── EXTERNAL_LINKS.md               外部資源連結
```

---

## 5. 給接手者的快速上手指南

### 如果你是「我自己，過幾週後回來」

1. 讀本檔的「3.3 待辦」，看下一步是什麼
2. 確認樣品到貨與否
3. 檢查 firmware/ 是否還是骨架（沒整合 MCP2515）
4. 從第 4 項「整合 MCP2515」開始

### 如果你是「另一位工程師接手」

1. 讀完整份 PROJECT.md（5 分鐘）
2. 讀 docs/AVAS規格單_精簡版.docx（理解產品要做什麼）
3. 讀 firmware/main/config.h（理解所有可調參數）
4. 讀 firmware/main/avas_logic.c（理解核心邏輯）
5. 跑一次 tools/xpt75e3_simulator.py（理解測試方式）

### 如果你是「給客戶看的人員」

1. 只讀 docs/ 裡的精簡版規格單與報價單
2. 不需要看 firmware/ 與 tools/

---

## 6. 重要提醒（不要踩雷）

### ⚠️ 韌體必須要做的事
- TWAI 必須是 LISTEN_ONLY 模式（這是給客戶的「物理保證」）
  → `can_reader.c` 的 `VEHICLE_CAN_DEBUG_NORMAL_MODE` 目前已是 **0**（listen-only），桌測若改 1 記得改回
- D4184 是高觸發 → `config.h` 的 `BUZZER_ACTIVE_HIGH = 1`（上板實測極性確認）
- 蜂鳴器跨接 1N4007/SS34 續流二極體（陰極朝 +24V）— 安全件不可省
- ~~MCP2515 / AW CAN / 120Ω 終端電阻~~ 已全部移除（改倒車蜂鳴器）

### ⚠️ 階段 3 桌面測試的踩雷紀錄（2026/05/12）

未來自己 / 接手工程師務必看完，省 4 小時：

1. **`xQueueOverwrite` 限定長度為 1**（main.c）
   → `speed_queue` 用 `xQueueCreate(1, ...)`，不能用 10

2. **ESP32-S3 DevKitC clone 板的「5V/in」腳不供電**
   → 該腳是「外部 5V 輸入用」，**不是** USB VBUS 輸出
   → MCP2515 必須**外接 5V**（手機充電頭 + 剝皮 USB 線最便宜）
   → 不接外部 5V 會掉到 2.5V，MCP2515 chip 半死、TJA1050 完全死，
     SPI / loopback 還能跑但 bus 上完全沒訊號

3. **MCP2515 模組晶振是 8MHz，函式庫要設 `MCP_8MHZ`**
   → 寫成 `MCP_16MHZ` 會讓實際 bit timing 慢一半

4. **MCP2515 函式庫的 125kbps 出廠取樣點是 62.5%，跟 CANopen/J1939 標準 87.5% 不匹配**
   → 已在 `components/mcp2515/mcp2515.h` 改成：
     - `MCP_8MHz_125kBPS_CFG2 = 0xB5`
     - `MCP_8MHz_125kBPS_CFG3 = 0x81`

5. **桌測 listen-only 模式時，USBCAN 會因為沒人 ACK 進 bus-off**
   → 加了 `VEHICLE_CAN_DEBUG_NORMAL_MODE` 開關（can_reader.c）
   → **量產前改回 0，恢復 listen-only**

6. **USBCAN-II 軟體狀態會卡住**
   → 切換波特率、Stop/Start 後若沒收訊號，**整個拔 USB 重插**最快

### ⚠️ 商務必須要做的事
- 規格書填空（公司名、客戶名、數量、金額）
- 規格書未提到的客戶要求一律 +5,000 NTD（CE 認證、24h 客服等）

### ⚠️ 不要做的事
- 不要打開 IP67 盒：拆過就無法保證防水
- 不要焊接到車輛 X1 端子：用 T 型分線盒或 Mobileye sensor
- 不要假設客戶會看完整版文件：永遠先給精簡版

---

## 7. 聯絡資訊

| 對象 | 聯絡方式 |
|---|---|
| 艾智威（AW 主機原廠）| zhaox@azowie.cn / 微信 AZW13128762505 |
| 廣成（USBCAN-II）| 13889110770（售前微信）|
| 客戶 | [待填] |

---

**最後更新**：2026/06/04（實車測試 → 改倒車蜂鳴器版：移除 AW/MCP2515，改 GPIO+D4184 驅動 24V 倒車蜂鳴器）
**版本**：V1.3
**作者**：[你的名字]
