# GPS → 車速 (CAN + VSS 脈衝) for Mobileye 8 — 交接規格

韌體在 `gps_vss/gps_vss.ino`。在 Claude Code 中說「讀 HANDOFF.md 和 gps_vss/gps_vss.ino」即可接續。

## 1. 背景
- 車輛：2001 Hino 手排貨卡，機械噴射、無 ECU、無原廠電子車速；時速表為 Yazaki TCO17（碼錶軟軸驅動，原廠代理樺崎確認無法取訊號，D18 感應器停產）。
- 目的：用 GPS 產生車速給 Mobileye 8。
- **決定採用：車速走 CAN（模擬華德 RAC profile），方向燈／煞車走 ME8 類比線。** VSS 脈衝輸出保留當備案。
- 現場只能實車測到約 20 km/h → 高速要靠 `sim` 模式在原地驗證。

## 2. 硬體（已確認）
| 項目 | 內容 |
|---|---|
| MCU 板 | Waveshare ESP32-S3-RS485-CAN（ESP32-S3R8、16MB flash、7–36V 螺絲端子供電、隔離 CAN TJA1051、隔離 RS485、USB-C 為 S3 原生 USB） |
| GPS | GEPRC **GEP-M10**（u-blox M10，3.3–5V，原廠 **115200** baud，10 Hz） |

### 板上腳位（依 Waveshare schematic / demo 確認）
| 功能 | GPIO |
|---|---|
| CAN TX / RX | 15 / 16 |
| RS485 TX / RX / EN | 17 / 18 / 21 |
| RTC PCF85063 SCL / SDA / INT | 38 / 39 / 40 |
| USB D- / D+ | 19 / 20 |
| 內部佔用（flash/PSRAM） | 33–37 |
| Strapping（避開） | 0, 3, 45, 46 |
| 無蜂鳴器；LED 為電源及 CAN/RS485 硬體指示，非 GPIO 控制 |

### 外露接頭
- **J4（SH1.0 4P）**：1=GPIO1、2=GPIO2、3=3V3、4=GND（3V3 來自 MP1605 DC-DC，2A）
- **P1（2.0mm 2×10）**：1=3V3、2=5V、3=GND、4=GND、5=TXD0、6=D+、7=RXD0、8=D-、9=IO3、10=IO14、11=IO4、12=IO13、13=IO5、14=IO12、15=IO6、16=IO11、17=IO7、18=IO10、19=IO8、20=IO9

### 接線
| 訊號 | 板子 | 對方 |
|---|---|---|
| GPS | J4-1 GPIO1 (RX) | GEP-M10 **TX** |
| GPS | J4-2 GPIO2 (TX) | GEP-M10 **RX** |
| GPS | **P1-2 5V** / J4-4 或 P1-4 GND | GEP-M10 VCC / GND（SDA/SCL 不接；**勿用 J4-3 3V3**，DC-DC 雜訊使靈敏度大降） |
| CAN | 端子 H / L | ME8 CAN-H / CAN-L；板上 120Ω 跳線插上（ME8 端無終端時也加 120Ω） |
| VSS 備案 | P1-11 GPIO4 → 1k → 2N3904 B；B–E 10k；C 4.7k 上拉 12V → ME8 橘線；E → P1-3 GND / 車身地 | |

- 韌體開機會自動偵測 GPS baud 及 TX/RX 方向，接反也能動（第一次接反過，已確認）。
- VSS 備案：3.3V GPIO 卡在 ME8 門檻，不可直接接；24V 車不可直接上拉到電瓶（充電 28–29V 超過 28V）。

## 3. CAN 車速輸出（華德 RAC profile）
來源：`Project\Can sniffing\RACEV\RAC CAN Message for Moblieye 500K.xlsx`
| 項目 | 內容 |
|---|---|
| ID | `0x0CFF0C22`（29-bit 擴展） |
| 鮑率 | **250 kbps**（2026-11-26 實車 ME8 確認可讀）；可用 `can 250` / `can 500` 即時切換並存 NVS，免重燒 |
| 週期 | 50 ms（20 Hz） |
| D0–D5 | 雨刷、右燈、左燈、遠燈、近燈、煞車 → **固定 0**（改走類比線） |
| D6–D7 | 車速 little-endian，0.01 km/h/bit（40 km/h → `A0 0F`） |
- TWAI **NO_ACK 模式**：ME8 可能只聽不 ACK，兩節點匯流排用一般模式會卡在重送。
- Bus-off / stopped 自動恢復。

## 4. Mobileye 限制與設定
- 類比車速（E-box 手冊 ME5/ME6）：3.3–28V、0–1 kHz；High ≥ 3.3V，Low < 2.8V。ME8 手冊未寫，假設相同。
- **ME8 Setup Wizard**：車速 = CAN（RAC/華德 profile）；方向燈、煞車 = Analog；不需填 VSS rate。
- **已確認**（2026-11-26）：RAC profile 下方向燈／煞車走 Analog 可正常運作。

## 5. 韌體功能（gps_vss.ino）
1. **GPS 設定**（UBX-CFG-VALSET，RAM layer，每次開機重送）——**已實測 5 筆全部 ACK**：
   - CFG-UART1OUTPROT-NMEA (0x10740002) = 0
   - CFG-UART1OUTPROT-UBX (0x10740001) = 1
   - CFG-MSGOUT-UBX_NAV_PVT_UART1 (0x20910007) = 1
   - CFG-NAVSPG-DYNMODEL (0x20110021) = 4（automotive）
   - CFG-RATE-MEAS (0x30210001) = 100 ms
2. **資料有效性**：NAV-PVT 需 gnssFixOK、fixType ≥ 3、sAcc ≤ 1500 mm/s；< 1.5 km/h 視為 0。
3. **斷訊處理**：最後有效車速維持 5 s，再 5 s 線性降到 0。
4. **輸出**：每 50 ms 同時更新 CAN 車速與 VSS 脈衝。
   - VSS：5000 pulse/km（1.389 Hz per km/h），20 kHz tick + 相位累加器（變頻不重設週期，低速不卡）。
5. **Serial 指令**（USB CDC，115200，換行 Newline）：`sim <kmh>`、`gps`、`stat`（含 GPS baud、PVT/ACK/NAK 計數、CAN tx_ok/tx_fail/rx/錯誤計數、speedRaw）、`can 250` / `can 500`（切換 CAN 鮑率並存 NVS）、`sat`（輪詢 NAV-SAT：聽到幾顆、≥30 dBHz 幾顆、各系統數量、最強 dBHz）。
6. 開機另送 CFG-SIGNAL（一次 VALSET）開啟 GPS/SBAS/GAL/BDS/QZSS。

### 編譯／燒錄
- Arduino-ESP32 **3.3.10**，FQBN `esp32:esp32:esp32s3:CDCOnBoot=cdc,FlashSize=16M`
- arduino-cli：`%LOCALAPPDATA%\Programs\Arduino IDE\resources\app\lib\backend\resources\arduino-cli.exe`
- 板子 COM3（USB VID 303A）

## 6. 驗證步驟
1. 室外 `stat` 確認 fix=3、sv > 6、sAcc < 1500。
2. CAN：ME8 選 RAC profile → `sim 20/40/60/100/120`，ME8 顯示應一致（不用校正）。
3. 方向燈、煞車（類比）觸發，確認 ME8 有反應。
4. `gps` 模式實車 20 km/h 與 TCO17 對照。
5. （備案 VSS）示波器 `sim 40` = 55.6 Hz、`sim 120` = 166.7 Hz；ME8 VSS rate 先填 5000，新值 = 5000 × 顯示 / 40。

## 7. 現狀（2026-12-03）
- ✅ 已移植、編譯、燒錄到板子；GPS 通訊正常（115200、NAV-PVT 10 Hz、VALSET 全 ACK）。
- ✅ CAN 250k 發送正常（`sim 40` → D6/D7 = A0 0F，tx_ok 41 / fail 0，未接 ME8）。
- ✅ **2026-11-26 接 ME8 實測**：CAN 250k，ME8 正確顯示 `sim 40` = 40 km/h；sim 20/60/100/120 ME8 顯示全部一致（線性正確，無需校正）。
  - 首次接上時 busErr 每秒數萬、tx_fail 持續增加；現場將某處改為 0Ω 後錯誤歸零（待補記：改的是哪個元件）。
- ✅ 2026-11-26 室外取得 3D 定位（fix=3、sv=4、sAcc≈530 mm/s，靜止車速 0 正確）。
  - ⚠️ 訊號偏弱：只聽到 GPS/QZSS/SBAS 5–10 顆、最強 33–37 dBHz，從未聽到 GAL/BDS（已加 CFG-SIGNAL 開 GAL/BDS，VALSET 有 ACK，但仍未出現）。
  - ✅ **GEP-M10 VCC 改接 P1 pin 2（5V）後明顯改善**：聽到 10–12 顆（≥30 dBHz 5–6 顆）、使用 6 顆、最強 39 dBHz、sAcc ≈ 190 mm/s（3V3 時 530–1900），開始出現 BDS。→ **GPS 電源一律接 5V**。
- ✅ 實車行駛：GPS 車速經 CAN 送 ME8，車速正常。
- ✅ 2026-11-26：RAC profile 下類比方向燈（左／右）與煞車測試正常（CAN D0–D5 送 0 不影響）。
- ⏳ VSS 脈衝輸出未用示波器量測（備案）。
