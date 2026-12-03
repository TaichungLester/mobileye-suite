> 原 `antipinch-gateway` repo 的 README，路徑已改成 mobileye-suite 的結構。

# 防夾閘道

巴士二代防夾狀態回傳：Waveshare ESP32-S3-RS485-CAN 監聽車身 CAN 0x18FFA1D9，經車上 Wi-Fi 上傳到 CSBus、斗立兩站（adas.v2）。與 Mobileye 轉譯器是不同模組、不同韌體。

| 目錄 | 內容 |
|---|---|
| [firmware/antipinch-wifi](../../firmware/antipinch-wifi/README.md) | 正式韌體（ESP-IDF 5.3.1），從 Mobileye 轉譯器 0.5.4 分出 |
| [firmware/antipinch-wifi/斗立_防夾JSON格式_1.0.0.md](../../firmware/antipinch-wifi/斗立_防夾JSON格式_1.0.0.md) | 給斗立／CSBus 核對的上傳格式與待確認事項 |
| [tools/mois_capture](../../tools/mois_capture/README.md) | MOIS（航銓 SAI-623N）UART 現場錄製工具：第二塊 Waveshare 板子＋筆電存檔，判定 CRC 表版本 |
| [archive/antipinch-prototype](../../archive/antipinch-prototype/README.md) | 早期 Arduino 原型（MOIS UART + 防夾，MQTT），僅供參考，不再維護。MOIS SAI-623N 協議解析與 CRC 表誤植說明在這裡 |

## 現況（2026-11-04）

- 1.0.0 已燒錄測試模組 MAC `28:84:85:B4:10:B4`，開機正常；兩站上傳尚未在 CS-BUS-WIFI 實測。
- 待斗立確認 `ANTIPINCH_FAULT`、`device_type` 可入庫，並以 MAC 綁車。
- 2026-11-11 現場測防夾：確認正常時 Byte 1 是否為 0x00（廠商錄包恆為 0x02）。
- MOIS 等廠商提供 CRC 表、TX 電壓、腳位後再評估是否加入。
