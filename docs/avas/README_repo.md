> 原 `avas-can` repo 的 README，路徑已改成 mobileye-suite 的結構。

# AVAS / Mobileye CAN — 車載低速警示音與 ADAS 資料單元

港區貨櫃牽引車用的兩個相關產品，共用同一套 ESP32-S3 硬體基礎。

| 產品 | 功能 | 狀態 |
|---|---|---|
| **AVAS v3** | 讀車速 → 低速時經 RS485 命令喇叭播放警示音 | 模組配線版桌測通過（2026-08-04）；Waveshare 板版桌測通過（2026-08-25） |
| **Mobileye 資料單元** | 讀 Mobileye CAN → 轉譯 → 記錄事件 + RS232 輸出 | 硬體架構定案（四輪 review），韌體未開工 |

---

## 目錄

```
firmware/
  avas-v3/              量產版（模組配線：VP230 + 藍色 TTL485）
  avas-v3-waveshare/    Waveshare ESP32-S3-RS485-CAN 板版
docs/avas/
  avas_v3/              接線、BOM、交接文件
  mobileye_unit/        硬體架構、接線、review brief
hardware/avas-pcb/      AVAS v3 carrier board（KiCad）
tools/avas/
  log_can.py/.bat       現場 CAN 紀錄工具（自動找板子、存檔）
```

---

## 兩個韌體版本的差異

**原本的設計是邏輯完全相同，只有腳位與 sdkconfig 不同。**

> ⚠️ **目前實際上不同步（2026-12-03 整合時發現）**：`avas-v3`（量產版）停在 `3.0.0`，
> 以下三個實車修正只進了 `avas-v3-waveshare`（`3.1.0`），量產版都還沒有：
>
> 1. XCMG 車速抖動造成喇叭行為不可預測（2026-08-28）
> 2. 靜音指令遺失後一直停不下來 → 靜音改成每 `STOP_REPEAT_MS` 重送（2026-08-28）
> 3. 喇叭偶爾整段不播 → 播放改為閉迴路：補送 + 每秒查詢狀態（3.1.0，2026-09-24）
>
> 移植前要先確認：量產版的藍色 TTL485 模組是**自動方向**，而 3.1.0 的閉迴路需要讀回喇叭回覆，
> 要先確認這個模組能收到回覆。詳細差異見 `git diff --no-index firmware/avas-v3/main firmware/avas-v3-waveshare/main`。

| | `avas_v3`（量產） | `avas_v3_waveshare` |
|---|---|---|
| 板子 | ESP32-S3-DevKitC-1 N16R8 + 模組配線 | Waveshare ESP32-S3-RS485-CAN |
| CAN TX/RX | GPIO 5 / 4 | **GPIO 15 / 16** |
| RS485 TX/RX | GPIO 17 / 18 | GPIO 17 / 18（巧合相同） |
| **RS485 DE** | GPIO 16 | **GPIO 21** ★ |
| CAN 收發器 | VP230（SN65HVD230） | TJA1051T/3（**隔離**） |
| RS485 收發器 | 藍色模組（自動方向） | SP3485EN（**DE 需真的驅動**） |
| Flash | 8MB 設定 | 16MB |

> ★ **DE 從 16 改成 21 是必須的** —— GPIO16 在 Waveshare 板上是 CAN RX，
> 沿用舊值會讓 ESP32 輸出對打隔離器輸出（推挽對衝，會傷硬體）。
> 詳見 `firmware/avas-v3-waveshare/README_WAVESHARE.md`。

---

## 建置

```bash
# ESP-IDF v5.3.1
idf.py -p COMx flash monitor
```

⚠️ **`sdkconfig*` 檔一律只寫英文** —— kconfgen 在繁中 Windows 上用 cp950 讀該檔，
UTF-8 中文會讓建置失敗。`config.h` 與 `.c` 用中文沒問題。

---

## 上車前必檢查

1. **`can_reader.c` 的 `VEHICLE_CAN_DEBUG_NORMAL_MODE` 必須是 `0`**（listen-only）
   開機應印 `車輛 CAN 已啟動：listen-only, 250kbps`；
   若看到 `★ Debug: NORMAL 模式` → 立刻斷電，燒錯版本。
   > 實測：NORMAL 模式在 Mobileye CAN Reader 的匯流排上會**每一幀都打斷**
   > CAN Reader → Mobileye 的連線（`bus_err` 每秒 +1599）。這是客戶的 ADAS 系統。

2. **CAN 終端電阻 —— 只要記一個數字：總阻抗 ~60Ω**
   斷電、我方板子**先不接**，量目標點的 H–L：
   - ≈120Ω → 板上跳線 **ON**（湊成 60Ω）
   - ≈60Ω → 板上跳線 **NC**（再加會變 40Ω，低於收發器最小負載）

3. **喇叭的 Type-C 拔掉**（插著＝USB 模式不播放）

---

## 現場紀錄

```
tools\log_can.bat
```

自動找板子、同時顯示與存檔（`canlog_YYYYMMDD_HHMMSS.txt`，每行有相對時間戳）。
⚠️ 與 `idf.py monitor` 不能同時開 —— 一個 COM 埠一次只能被一個程式持有。

---

## ⚠️ 不進本 repo 的東西

以下**不得**放入版本控制（`.gitignore` 有防呆，但正確做法是根本不放進來）：

- 財務／銀行資料（存摺、匯款明細、廠商報價單）
- 客戶單據、合約
- **Mobileye 原廠協定文件**（每頁標示 Proprietary and Confidential）
- **車廠專有 CAN 協定原件**（SANY / XCMG）
- 第三方軟體與驅動（GCANTools、艾智威配置工具）
- 音檔（`avas_sounds/`，85MB）與 3D 模型

需要引用時，用**我們自己整理的摘要**（例如 `docs/avas/mobileye_unit/HW_ARCH.md §3`），不放原件。
原始資料留在 Google Drive 專案資料夾。
