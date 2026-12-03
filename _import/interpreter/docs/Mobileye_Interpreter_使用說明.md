# Mobileye Interpreter 使用說明

版本：ESP32 韌體 BLE v0.2／Android App v0.2
適用硬體：Waveshare ESP32-S3-RS485-CAN（ESP32-S3R8、16 MB Flash）

## 1. 系統功能

- 接收 Mobileye CAN 訊號並依 AT35 V3.7a 規則解譯。
- 透過 BLE 即時傳送 AT35 警示至 Android 手機。
- 將警示開始、結束、日期、時間、車速與車號保存為每日 CSV。
- ESP32 CSV 保存180天，儲存區約9.88 MiB。
- RAM 暫存最新1,024筆原始 CAN；重新開機後清除。
- 車號保存於 ESP32 NVS，設定一次後固定保留，除非再次修改。
- AT35警示同時輸出至板載RS485及SH1.0 GPIO2外接RS232轉換器，格式為9600、8N1。
- SH1.0 GPIO1提供630低電位警示：平時3.3 V，觸發時拉至0 V。

## 2. 硬體接線

1. 將 Mobileye／EyeCAN 的 CAN H 接至模組 `CAN H`。
2. 將 CAN L 接至模組 `CAN L`。
3. 模組可由 USB-C 供電，或由電源端子輸入 DC 7～36 V。
4. CAN 設定為11-bit ID、500 kbit/s。
5. 只有在模組位於 CAN 匯流排末端時，才啟用120 Ω終端電阻。

### RS232輸出接線

| SH1.0 | RS232-TTL模組TTL端 |
|---|---|
| GPIO2 | 經實測模組標示的 `TX`（該腳實際為模組TTL輸入） |
| 3V3 | VCC，模組須支援3.3 V |
| GND | GND |

RS232-TTL模組的另一個TTL資料腳不接。不同廠牌的TX／RX標示方向可能相反；本機使用的模組已由連續資料量測確認，應接標示為 `TX` 的腳。RS232參數為9600 baud、8 data bits、no parity、1 stop bit。

### 630低電位警示

SH1.0 GPIO1平時為3.3 V，630警示觸發時為0 V。GPIO1只能作3.3 V邏輯控制；若連接12 V／24 V語音喇叭或車用設備，必須使用光耦、電晶體或繼電器隔離，不可將車輛12 V或24 V直接接到ESP32 GPIO。

## 3. 安裝 Android App

APK 可由本專案的 GitHub Releases 頁面下載：

`MobileyeDataReceiver-v0.2-debug.apk`

1. 將 APK 安裝至 Android 8.0以上手機。
2. 第一次啟動時允許「附近裝置／藍牙」權限。
3. 開啟手機藍牙。

## 4. BLE 連線

1. 啟動 ESP32 模組。
2. 開啟「Mobileye 資料接收器」。
3. PIN 保持預設 `630630`。
4. 按「掃描 BLE」。
5. 選擇 `Mobileye-Interpreter`。
6. 顯示「Mobileye BLE 已就緒」代表連線完成。

連線成功後 App 會自動：

- 執行 PIN 驗證。
- 將手機日期時間同步至 ESP32 RTC。
- 讀取目前車號、規則版本、CAN 暫存筆數及保存天數。

## 5. 設定車號

1. 在「車號」欄輸入1～23個英文字母、數字、`-` 或 `_`。
2. 按「設定車號」。
3. 通訊紀錄顯示 `OK VEHICLE` 即設定成功並立即生效。

車號只需設定一次。ESP32 斷電、重新開機或更新韌體後仍會保留；換車時再修改即可。

## 6. App 功能

| 按鈕 | 功能 |
|---|---|
| INFO | 顯示車號、規則、CAN暫存量與保存天數。 |
| LIST | 列出 ESP32 內的每日 CSV。 |
| RAW CAN | 讀取 RAM 中最新的原始 CAN 封包。 |
| LIVE ON | 開始接收即時 AT35，並在手機建立即時 CSV。 |
| LIVE OFF | 停止即時接收並關閉手機 CSV。 |
| 下載 CSV | 將指定的 ESP32 CSV 下載至手機。 |
| 查看／隱藏 AT35 警示規則 | 在 App 內顯示目前規則說明。 |

手機檔案位置：

`Android/data/com.adasmobile.mobileyereceiver/files/Documents/MobileyeReceiver/`

## 7. ESP32 CSV 格式

每日檔名格式為 `車號_YYYYMMDD.csv`，例如車號 `abc123` 在 2026-08-27 的檔案為 `abc123_20260827.csv`。車號設定後會保存在 ESP32，除非使用者修改，否則重新開機後仍沿用同一車號。舊版已存在的 `YYYYMMDD.csv` 仍可列出及下載。

| 欄位 | 說明 |
|---|---|
| vehicle | 車號 |
| event | AT35事件代碼 |
| phase | START或COMPLETE |
| start_date / start_time | 觸發開始日期與時間 |
| end_date / end_time | 觸發結束日期與時間 |
| duration_s | 持續秒數 |
| start_speed_kph / end_speed_kph | 開始／結束車速 |
| note | 系統狀態等補充資料 |

ESP32 保留最近180天檔案。記錄區約9.88 MiB；下載到手機後僅受手機剩餘空間限制。

## 8. AT35 V3.7a 規則摘要

| 代碼 | 條件 |
|---|---|
| H2 | LDW後5秒內發生H3 |
| H3 | Mobileye sound type 3 |
| H4 | 0 &lt; HMW ≤ 1.4秒，持續5秒 |
| H5 | 0 &lt; HMW ≤ 1.0秒，持續3秒 |
| F1 | HMW絕對變化≥0.4秒後3秒內FCW |
| F2 | LDW後5秒內FCW |
| F3 | FCW且0 &lt; HMW ≤ 1.4秒 |
| F4 | FCW且sound type 6 |
| L1 | 60秒內第5次LDW，車速≥20 km/h |
| L2 | 120秒內第3次未打方向燈LDW |
| L3／L4 | 右／左LDW |
| S1／S2 | 約1秒內加速≥8／減速≥10 km/h |
| U1 | 行人FCW |
| U2 | Mobileye sound type 5 |
| B1／B2 | 左邊鏡頭（CAN 0x610）：行人碰撞警示／危險區域 |
| B3／B4 | 右邊鏡頭（CAN 0x620）：行人碰撞警示／危險區域 |
| B5／B6 | 前方 MOIS 鏡頭（CAN 0x630）：行人碰撞警示／危險區域 |
| SYS | 低能見度、維修或系統錯誤 |

H1未在提供的AT35檔案中定義，因此目前不產生H1。

## 9. EyeCAN 測試

將合法取得的 EyeCAN Single Warning Tests 放在本機測試資料夾；測試檔不隨本專案散布。

1. 確認 EyeCAN 與 ESP32 的 CAN H、CAN L 已接妥。
2. 在 App 連線完成後按 `LIVE ON`。
3. 由 Single Warning Tests 逐一發送警示。
4. 確認「即時 AT35」顯示正確事件。
5. 按 `LIST`，確認當日 CSV 已建立。
6. 下載 CSV，核對車號、日期時間及開始／結束時間。

建議至少測試 H2～H5、F1～F4、L1～L4、S1～S2、U1～U2、B1～B6及SYS。

## 10. 故障排除

- 掃不到裝置：確認 ESP32 已供電、手機藍牙已開啟，然後重新按「掃描 BLE」。
- PIN錯誤：確認使用 `630630`。
- 顯示 `vehicle=UNSET`：輸入正式車號並按「設定車號」。
- RAW顯示0筆：確認 EyeCAN 正在送出500 kbit/s CAN，並檢查H／L接線及終端電阻。
- 日期錯誤：重新連線 App，系統會自動校時。
- 沒有即時警示：先按 `LIVE ON`，再確認 EyeCAN 封包符合 Mobileye CAN 位元定義。
- RS232無資料：確認使用9600、8N1，GPIO2接至本次實測模組標示的TTL `TX`，並確認DB9的TX／RX交叉及GND。
