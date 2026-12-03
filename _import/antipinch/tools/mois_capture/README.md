# MOIS UART 現場錄製工具

用第二塊 Waveshare ESP32-S3-RS485-CAN 錄航銓 SAI-623N（中興 MOIS）的 UART 輸出，現場即時看解析結果，同時在筆電存檔。不開 Wi-Fi、不碰 CAN。

## 接線前一定要先量電壓

**ESP32 只能接 3.3V。** MOIS 上電、ESP32 先不要接，電表黑棒接 MOIS GND、紅棒接 MOIS TX：

| 量到 | 怎麼接 |
|---|---|
| 約 3.3V | MOIS TX 直接接 GPIO1 |
| 約 5V | MOIS TX ─ 1kΩ ─ GPIO1 ─ 2kΩ ─ GND |
| 負電壓或 ±5～12V | 是 RS232，不能接，要加 MAX3232 |

接線：MOIS TX → **GPIO1**，MOIS GND → 板子 GND（一定要共地）。**不要**把板子任何腳接到 MOIS RX。

## 燒錄

Arduino IDE 開 `mois_capture.ino`，開發板選 ESP32S3 Dev Module、USB CDC On Boot = Enabled，上傳。或：

```bash
arduino-cli compile -u -p COMx --fqbn "esp32:esp32:esp32s3:CDCOnBoot=cdc" tools/mois_capture
```

## 現場使用

```bash
python tools/mois_capture/capture.py COMx 中興_車號_車頭MOIS
```

- 每行加上電腦時間，存到 `tools/mois_capture/logs/`（不進 Git）。
- 輸入文字按 Enter 會寫成備註，例如輸入 `人走進紅框` 再開始走，回來對照很方便。
- 輸入 `b` 切換鮑率（19200→9600→38400→57600→115200），`r` 清除統計，`s` 立刻印統計。
- 沒有 Python 也可以用 Arduino IDE 序列埠監控視窗（115200），只是不會自動存檔。

## 輸出

```
[MOIS]    5230 +  100ms 55 55 00 01 0E 00 00 00 00 00 00 2E AA AA  CRC版本0 err=0 人=1 報警=0x0E(5級)
[RAW]     5300  3 bytes: 00 55 13  |.U.|
[BAD]     5400 55 55 00 01 0B 00 00 00 00 00 00 6F AA AA  CRC 三版都不符
[SUM] 鮑率 19200  收到 1400 bytes  RX 目前電位=高(閒置正常)
[SUM] 合法 100 包  CRC 錯 0  結尾錯 0
[SUM] 間隔 平均 100ms  最短 98ms  最長 103ms
[SUM] 看過的狀態: err0/人0/0x00×80 err0/人1/0x0E×20
[SUM] CRC 判定：有人+1級 吻合原表，有人+3級 尚未錄到
```

| 標籤 | 意思 |
|---|---|
| `[MOIS]` | 合法封包：板子時間、和上一包的間隔、14 bytes、吻合的 CRC 版本、解析結果 |
| `[RAW]` | 不屬於合法封包的位元組，右邊是可讀文字。開機訊息、其他格式會出現在這裡 |
| `[BAD]` | 長得像封包但 CRC 或結尾不對 |
| `[SUM]` | 每 10 秒統計 |

CRC 版本：0 = PDF 原表，1 = 第 17 列第 1 格（idx 0x80）改 A6，2 = 第 25 列第 3 格（idx 0xC2）改 A6。三版只有少數狀態算出來不同，所以要錄到「**有人＋報警 1 級（0x0A）**」和「**有人＋報警 3 級（0x0C）**」，`[SUM]` 才會給出判定。

## 現場錄製清單

每段開始前輸入備註。

| # | 情境 | 要看什麼 |
|---|---|---|
| 1 | MOIS 斷電狀態下接好，再上電 | 開機會不會送 `[RAW]` 文字或其他格式 |
| 2 | 畫面淨空 1 分鐘 | 沒人時有沒有持續送、`[SUM]` 間隔（發送週期） |
| 3 | 人站在紅框外 | 人=1、報警=0x00 |
| 4 | 人從紅框邊緣**慢慢**走到最深處 | 報警值往哪個方向變（0x0A→0x13 還是反過來），盡量讓每一級都出現 |
| 5 | 重複 4，直到 `[SUM]` 顯示 1 級、3 級都已錄到 | CRC 判定 |
| 6 | 遮住鏡頭 | err 會不會變 1 |
| 7 | 拔 MOIS 電源再插回 | 中斷與恢復的樣子 |

**沒接線時**顯示「RX 目前電位=低」、「收到 1 bytes」是正常的（RX 腳有內部下拉，持續低電位會被判讀成一個 0x00）。

**接上後完全沒有輸出**：先看 `[SUM]` 的 RX 電位。低 = 沒接好、TX 找錯腳或反相；高但收到 0 bytes = MOIS 沒在送；有 bytes 但全是 `[RAW]` 亂碼 = 鮑率不對，按 `b` 換。

帶回來：`logs/` 底下的紀錄檔，以及 MOIS TX 電壓、接頭腳位照片、MOIS（或 AI BOX）到防夾模組安裝位置的線長。
