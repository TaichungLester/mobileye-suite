# 接線 — 客製音檔喇叭版（V3 ESP32-C3）

> S3 版接線在 [wiring.md](wiring.md)；本檔是 **ESP32-C3 SuperMini** 版本。
> 差異只在 GPIO 腳號（C3 沒有 GPIO 15/16/17/18），其餘（電源、Mobileye、RS485 模組、喇叭 9 芯線）完全相同。

---

## 1. 電源拓撲（同 S3 版）

```
車輛點菸器 24V(+) ──┬──→ 8–40V→5V 轉換器 IN(+) ──→ 5V ──┬──→ ESP32-C3 5V pin
                    │                                    └──→ Mobileye sensor 5V+
                    │                          ESP32 3V3 ──────→ SN65HVD230 VCC
                    │                          5V OUT ─────────→ TTL485-V2.0 / MAX13487 VCC
                    └────────────────────────────────────→ AW-S24FS-P 喇叭 红(24V)
車輛點菸器 24V(-) ──→ 轉換器 IN(-) / 喇叭 黑(0V) / 全部共地
```

⚠️ **共地是關鍵**（非隔離）：ESP32 GND、RS485 模組 GND、喇叭 黑(0V)、24V(−)、SN65、Mobileye 全部接通。
⚠️ 喇叭走 24V 直入（DC12-36V），**不經 ESP32**；ESP32 只用 RS485 控它播哪首+音量。

**ESP32-C3 SuperMini 供電**：
- 板上 `5V` pin 接 DC-DC 的 5V OUT（板子有內建 3.3V LDO）
- 或用 USB-C 直接供電（桌測時，跟 5V pin 二擇一）

---

## 2. 車輛 CAN（讀車速，listen-only）— SN65HVD230

| ESP32-C3 | SN65HVD230 | 備註 |
|---|---|---|
| **GPIO 4** (RX) | CRX | 跟 S3 版一樣 |
| **GPIO 5** (TX) | CTX | listen-only 不發訊，但仍要接 |
| **3V3** | VCC | ⚠️ 3.3V 不是 5V |
| GND | GND | |
| — | CANH / CANL | 接 Mobileye sensor 輸出 H/L |

> 不需 120Ω（listen-only 只監聽）。

---

## 3. 喇叭 RS485 — TTL485-V2.0（MAX13487 自動方向模組）

| TTL485 板上接點 | 接到 | 備註 |
|---|---|---|
| VCC | DC-DC **5V OUT** | MAX13487 規格為 4.75～5.25V |
| GND | ESP32 GND（共地）| |
| **RXD** | ESP32 **GPIO 6（TX）** | ★ C3 版改用 GPIO 6（S3 版是 GPIO 17）|
| **TXD** | **不接** | MAX13487 以 5V 供電時，TXD/RO 高電位可能接近 5V，不可直入 ESP32 |
| A | 喇叭 白(A) | |
| B | 喇叭 蓝(B) | |

> ⚠️ `TXD/RXD` 是模組端的標示。目前系統只發送命令，所以只接 **ESP32 GPIO 6 → 模組 RXD**；模組 TXD 留空。
> TTL485-V2.0（MAX13487）自動切換方向，板上沒有 `DE/RE`；韌體 `AW_RS485_DE_GPIO=10` 但**不接**（保留腳）。

若改用有 `DI / RO / DE / RE` 接點的 MAX3485 模組，才依下列方式接（**C3 腳號**）：
- `DI → GPIO 6`
- `RO → GPIO 7`（可不接）
- `DE + RE → GPIO 10`

---

## 4. 喇叭 9 芯線（同 S3 版）

| 線色 | 接到 |
|---|---|
| 红 (24V) | 24V(+) |
| 黑 (0V) | 24V(−) / 共地 |
| 白 (A) | RS485 模組 A |
| 蓝 (B) | RS485 模組 B |
| 绿/黄 (CAN H/L) | **不接，絕緣** |
| 橙/紫/棕 (RS232) | **不接，絕緣** |

> ⚠️ 喇叭 Type-C 只在「拷音檔/配置工具」時接電腦；**正常運行務必拔掉**（插著=USB 模式不播放）。
> 喇叭出廠預設：自訂協議、9600 8N1、循環播放——維持預設即可。

---

## 5. 狀態 LED（可選）

```
ESP32-C3 GPIO 20 ──[1kΩ]──►|──(綠 LED)── GND
```

（S3 版用 GPIO 15；C3 沒有 GPIO 15，改用 GPIO 20）

---

## 6. 用到的腳（C3 版）

`GPIO 4 / GPIO 5`（CAN）、`GPIO 6`（RS485 主訊號）、`GPIO 7`（RS485 RX 保留、不接）、`GPIO 10`（RS485 DE 保留、不接）、`GPIO 20`（LED，可選）、`3V3`、`5V pin`、`GND`。

**C3 SuperMini 腳位對照圖**（板子俯視、USB-C 朝上）：

```
       ┌──────USB-C──────┐
       │                 │
   GPIO5 ●   ESP32-C3    ● 5V pin
   GPIO4 ●   SuperMini   ● GND
   GPIO3 ●                ● 3V3
   GPIO2 ●                ● GPIO21
   GPIO1 ●                ● GPIO20 ← LED
   GPIO0 ●                ● GPIO10 ← DE (不接)
       │                 │
       └─────────────────┘
        GPIO6 GPIO7 GPIO8 GPIO9
          ↑    ↑   (避)  (避)
        RS485 RS485
         TX   RX
        (主)  (不接)
```

⚠️ **避開 GPIO 8/9**（strapping pins，開機瞬間會被讀，接錯會影響開機模式）。

---

## 7. 上電測試順序（同 S3 版流程）

1. 先只接 24V 進轉換器，量 5V 輸出 4.75~5.25V 才 OK。
2. 接 ESP32-C3 / SN65 / RS485 模組 / 喇叭（喇叭 24V、Type-C 拔掉、全共地）。
3. 桌測讀 CAN：`can_reader.c` 第 27 行 `VEHICLE_CAN_DEBUG_NORMAL_MODE` 改 **1**，用模擬器送車速。
4. 車速 0→5：播 AW001；→0→5：換 AW002；>10：靜音。monitor 印 `車速: N`、`→ 播 AWxxx`。
5. **上車前第 27 行改回 0**（listen-only）。

---

## 8. S3 vs C3 GPIO 對照表（快速查閱）

| 用途 | S3（原版）| **C3（本檔）** |
|---|---|---|
| CAN RX | GPIO 4 | **GPIO 4** |
| CAN TX | GPIO 5 | **GPIO 5** |
| RS485 主訊號（→ 模組 RXD）| GPIO 17 | **GPIO 6** |
| RS485 RX（不接）| GPIO 18 | **GPIO 7** |
| RS485 DE（不接）| GPIO 16 | **GPIO 10** |
| 狀態 LED | GPIO 15 | **GPIO 20** |
| UART port（韌體）| `UART_NUM_2` | **`UART_NUM_1`** |

---

## 9. 量產組裝/防震/防潮

同 S3 版 [wiring.md 第 7 節](wiring.md)。差異只在：
- 換 ESP32-C3 SuperMini（更小、USB-C 直接燒）
- 塑膠盒有更多空間
- 不用 CH343 driver

---

## 版本

| 版本 | 日期 | 變更 |
|---|---|---|
| V3.0 (C3) | 2026-07-22 | 從 S3 版接線改 GPIO 腳號、其餘不變 |
