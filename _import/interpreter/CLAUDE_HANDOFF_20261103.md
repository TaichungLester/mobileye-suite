# Mobileye 轉譯器｜Claude 接手文件

更新：2026-11-03（台北時間）。此文件是交接狀態，不是執行 OTA 的授權。

## 1. 先看這五件事

1. 使用者最新提供：**最新 OTA 版本 0.5.4，sequence = 4**。指定車輛 EAL-3587，MAC `28:84:85:56:8A:EC`。本次沒有連設備讀取 ota_status，所以「指令紀錄」與「實機成功更新」須分開確認。
2. 後續簽章 sequence 必須大於裝置最高已受理值，包含失敗指令。以使用者目前紀錄，下一個至少 5；若設備回報更高，使用回報值再加一。**不可再使用 4。**
3. 本次已將 0.5.3／0.5.4 程式、測試、更新說明及本交接納入 Git 提交；`7fdfefd` 是此次提交前的 0.5.2 基線。接手時先 `git log -3 --oneline` 與 `git status`，確認 GitHub main 已含本文件與 driving_engine。**不要 reset/checkout 覆蓋額外本機修改。** 韌體 bin、私有設定、原始記錄與 output/tmp 分析產物不隨此提交公開。
4. 急加速、急減速預設啟用；急轉彎程式已加入，但 `turn_axis_confirmed=false`。ME8 yaw 已有實車證據；不能用 ME8 的結果替 EAL-3587 的 ME6 神盾解除鎖定。
5. 不增加「轉彎沒打方向燈」。既有 LDW_LEFT／LDW_RIGHT 不合併。不補傳，HTTP 失敗不重送。

## 2. 專案與檔案位置

| 用途 | 路徑 |
|---|---|
| Git 工作區 | `D:\Users\user\OneDrive\文件\藍芽轉譯器` |
| GitHub | https://github.com/TaichungLester/mobileye-interpreter |
| Repo 韌體鏡像 | `D:\Users\user\OneDrive\文件\藍芽轉譯器\work\mobileye_wifi` |
| 實際 ESP-IDF 編譯專案 | `D:\esp\mobileye_wifi` |
| Repo Cubi server 程式 | `D:\Users\user\OneDrive\文件\藍芽轉譯器\work\mobileye_server` |
| 本機另一份 server 目錄 | `D:\esp\mobileye_server`（不保證與 repo 最新檔相同） |
| 0.5.4 發行目錄 | `D:\esp\mobileye_wifi\releases\0.5.4` |
| 離線分析與文件 | 工作區的 `output\reports`、`output\documents` |
| 離線分析工具 | 工作區的 `tmp\review_20261031` |

本次比對兩處韌體 `main` 的所有現有檔案，內容相同。其他目錄未作完整逐檔同步驗證。後續選定一處修改並同步另一處，不能只改 repo 卻燒錄 D:\esp 的舊程式。

### 0.5.4 韌體

- 檔案：`D:\esp\mobileye_wifi\releases\0.5.4\mobileye_wifi.bin`
- 大小：1,160,080 bytes
- SHA256：`955dffc4f17625f70946a9b24a5ac08fa02aabc457eff9075d6dcce2be02b785`
- 預定下載網址：`https://lestercubi.tailbd3f34.ts.net/firmware/mobileye_wifi_0.5.4.bin`
- 本次只驗證本機檔案；未重新驗證此公開網址或巴士端下載結果。
- 發行目錄的 `RELEASE_0.5.4.json`、更新說明仍保留「當時僅編譯未部署」的歷史描述。本文件補上使用者最新 OTA sequence 4；不能把舊文字誤當成目前最新指令狀態。

## 3. 硬體、CAN 與正常上傳架構

- 轉譯器：Waveshare ESP32-S3-RS485-CAN；ESP32-S3，16 MB Flash、8 MB PSRAM。
- CAN：500 kbit/s，Standard 11-bit ID；TWAI TX GPIO15、RX GPIO16。
- 既有警示解碼：0x700、0x760、0x610、0x620、0x630；MOIS 預設 0x630，採側鏡頭格式。
- 新增 GYRO 接收：0x703。
- EyeCAN 桌上測試紀錄：模組 CAN jumper 調 120 Ω；實車應依既有總線兩端終端配置，不可一律額外加 120 Ω。
- 網路：轉譯器 → 車上 Wi-Fi AP → Internet → 兩個後台。

兩個 ADAS 接收站：

1. CSBUS：`https://www.csbus.com.tw/Api_Adas_ScheTime.aspx`
2. 斗立主站：`https://www.matificial.com/Api_Adas_ScheTime.aspx`

Cubi 原則上供韌體下載；另有指定 MAC 的 GYRO 診斷路徑，**不是第三個一般 ADAS 上傳站**。

## 4. 既有 JSON 與業務規則（不要改回早期設計）

- 正常協議為 `adas.v2`，JSON；保留現有取樣、警報、DEVICE_STATUS 心跳架構。
- 事件時間與週期取樣時間分開；到各站取樣週期時帶當下資料與待送事件。
- 車號與客戶綁定由後台管理；可接收斗立 car_no 保存，但不需要再回傳車號。
- 每站獨立 `sample_rate`（事件／取樣上傳間隔秒數）；只採斗立 `diagno_rate` 作心跳間隔。
- 未回覆的參數保留最近設定，不能把缺欄位當作 0 或清空。
- 原預設事件週期 20 秒，心跳 300 秒；遠端已有設定時以保存值為準。
- 每站 live buffer 1024 筆。沒有三天離線保存；早期離線補傳方案已取消。
- 沒網路不保存歷史補傳；已連網但 HTTP 失敗也丟棄，不重試。
- 精簡計次事件只要 `code`、`start_time_ms`，不要加回 count、event_id、last_seen/end 時間。
- 持續型事件如 HMW、PDZ 保留 `active_duration_sec`；已移除上傳 `duration_sec`。不要把持續型全部改成計次型。
- HEADWAY_LOW 已移除，不要重新加入；HMW 按 Mobileye 原警示處理。
- VEHICLE_STATE 已取消；DEVICE_STATUS 主要表示 CAN 是否收到，並保留現行錯誤／診斷欄位。
- 無有效校時，事件時間可為 null；後台收件時間與事件產生時間不同，不得假造事件時間。
- 預期去重依 MAC + code + start_time_ms；同一事件持續更新另依現行格式處理。
- 目前精確上傳欄位請以 `main/event_metrics.h`、`main/cloud.c`、`API_SPEC.md` 及測試為準，不能用很早期 adas.v1 範例覆蓋。

## 5. 新功能 0.5.4

只新增急加速、急減速、急轉彎；不是踩煞車辨識、違規判定或駕駛責任判定。

| 功能 | code | 預設條件 |
|---|---|---|
| 中級急加速 | HARSH_ACCEL_M | ≥1.5 m/s²，持續 0.3 s |
| 重級急加速 | HARSH_ACCEL_H | ≥2.5 m/s²，持續 0.3 s |
| 中級急減速 | HARSH_DECEL_M | 減速度大小 ≥2.0 m/s²，持續 0.3 s |
| 重級急減速 | HARSH_DECEL_H | 減速度大小 ≥3.0 m/s²，持續 0.3 s |
| 急轉彎強度 | HARSH_TURN | abs(v × yaw) >1.0 m/s²，車速 ≥10 km/h，持續 0.5 s，軸向鎖須解除 |

- 車速來自 0x760 byte1 bit7 有效旗標；255 無效。以實際單調接收時間作最近 1 秒回歸，至少 6 筆、涵蓋 0.8 秒。
- 轉彎使用 yaw rad/s × 車速 m/s；這是側向強度估算，不是乘客位置直接測得的側向加速度。
- 同一持續事件結束才送一筆；中級升重級只保留最高確認級別。
- 加減速解除：對應方向加速度低於 0.5 m/s² 持續 1 秒；轉彎解除：低於進入門檻一半持續 1 秒。
- 速度／GYRO 間隔 >300 ms 不跨缺口計算。>15 m/s² 單筆速度跳變會重建視窗。
- 離線、參數變更、停用時清除進行中狀態，避免跨設定拼接。
- 新 code 範例：`{"code":"HARSH_TURN","start_time_ms":1793300040000}`。範例時間不是真實事件。

### 新參數與持久化

`main/driving_settings.c` 使用獨立 NVS namespace `adas_drive`；不改原 `adas_cfg` 的結構與 EV_COUNT。

斗立 HTTP 回覆可在最外層加入：

```json
{
  "sample_rate": 60,
  "diagno_rate": 300,
  "driving_behavior": {
    "version": 1,
    "enabled": true,
    "accel_medium_mps2": 1.5,
    "accel_heavy_mps2": 2.5,
    "decel_medium_mps2": 2.0,
    "decel_heavy_mps2": 3.0,
    "turn_threshold_mps2": 1.0,
    "turn_min_speed_kph": 10,
    "turn_axis_confirmed": false
  }
}
```

- 此 version 是行為設定版本，與 OTA sequence、外層 config_version 都不同。
- 遠端版本須大於已保存行為版本；同版／舊版忽略。局部更新省略欄位保留。
- 非法、null、未知、重複欄位整組拒絕；NVS 保存成功才套用。
- 只有目前設定的 matificial 端點可修改此物件；CSBUS／Cubi 不可。
- enabled=false 關新三項，不關原 Mobileye 警示。
- GET /api/config 可讀設定；本機 POST /api/config 可在認證與 CSRF 下單獨提交 driving_behavior，不能混其他舊設定欄位；網頁尚未新增對應表單。
- 加減速門檻中級至少 0.1、重級大於中級且 ≤10；轉彎 0.2–8；最低車速整數 3–100。
- 尚未核對 EAL-3587 現在的 driving_behavior.version 或鎖定值，不能假設出廠值就是設備現值。

## 6. GYRO：已確認與尚未確認

### ME8 已有證據

- 0x703 DLC 7；byte0 bit7 可用。
- bytes1–2 yaw、3–4 roll、5–6 pitch；signed int16 big-endian × -0.00875 deg/s。
- yaw 左轉正、右轉負，實車左右轉與獨立 IMU 比對一致。
- ME8 正常安裝時輸出對應車身校正座標，靜止偏移小；不是任何擺放方式都自動以重力重新定義車身 yaw。
- 0x760 bytes5–6 為相反原始值、乘 +0.00875 得同一 yaw；bit6 表示 gyro 可用。
- roll／pitch 正方向僅有擬合推導，尚未用實際上下坡／煞車作直接物理驗證。

### ME6 神盾不能直接套 ME8

- ME6 文件只定義 0x703 bytes1–2 X，其他 bytes 保留；gyro.dbc 與實錄確有三軸變化，**不能說 ME6 沒陀螺儀或只有一個物理軸**。
- 已有另一設備記錄顯示感測器座標傾斜約 33°、X 靜止偏移約 -0.8 deg/s；不能直接套在 EAL-3587。
- ME6 可有有效 0x703，0x760 卻為 0xAF、yaw bytes=0。因此不能把 0x760 bit6 當 ME6 通用必備條件。
- 現在缺 EAL-3587 同設備的靜止、直行與正常左右轉同步資料。該設備急轉彎鎖應先保留。
- 目前程式僅讀 bytes1–2，沒有 ME6 安裝角與偏移補償。
- 另一個 `esp32_vehicle` 專案在沒有 IMU 時會重播 GYRO；不能將此資料當作真實駕駛量測。當前 0.5.4 沒有自動辨識重播來源，不能隨便解除鎖。

**兩個專案不可混淆：**本專案 mobileye_wifi 0.5.x 是 Wi-Fi 轉譯器；ESP32-S3-CAN-2CH + LSM6DSO 的 esp32_vehicle 1.2.x 是另一套補送車輛／IMU 資料程式，不能互刷。

## 7. Cubi 診斷與實車資料

- 只限 MAC `28:84:85:56:8A:EC`，標記 EAL-3587；0.5.4 保留 0.5.3 診斷。
- 每約 20 秒獨立 POST：`https://lestercubi.tailbd3f34.ts.net/diagnostics/gyro`。
- schema `gyro.diag.v1`；最多 384 筆原始 0x703、鄰近車速 bytes／age、時間、累計統計與目前 driving_behavior。
- 無 0x703 時仍可回 frames=0；last 值必須一起看 fresh/age，不能當即時值。
- 診斷無補傳、不重送；不內建 GPS、不自動追蹤公車位置。
- Cubi receiver：repo `work\mobileye_server\gyro_diag_server.py`，只監聽 localhost:18082，Bearer token；GET 404 正常，無 token POST 401。
- Cubi 日誌：WSL `~/mobileye-gyro/gyro-data/gyro.jsonl`，5 MB 輪替、最多 10 份舊檔。
- 匯出：`python3 gyro_diag_export.py gyro-data/gyro.jsonl EAL-3587-gyro.csv`。
- 既有原 server localhost:18080、私有 dashboard:18081。不可執行 Funnel reset，也不可公開 18081。
- 完整架設步驟：repo `work\mobileye_server\CUBI_GYRO_0.5.3_設定步驟.txt`，其舊 0.5.3 bin 上架段落不要再照抄成新版。
- 本次沒有核對 Cubi 服務是否正在執行或最近巴士收件時間。

## 8. 測試證據與待辦

已完成：韌體編譯、主機 C 回歸測試、診斷 receiver 測試，以及 18 份 CAN 原始檔離線呼叫實際 C 判斷核心。

2026-11-03 提交前重跑：`tests\run_vehicle_tests.cmd` 全套成功（exit 0）；`python -m unittest -v test_gyro_diag_server.py` 三項成功。staged diff 格式檢查通過，私有設定檔確認被 Git ignore；output/tmp、bin 與原始資料未納入提交。這些主機測試不代表實機 OTA 成功。

離線報告：

- `D:\Users\user\OneDrive\文件\藍芽轉譯器\output\reports\GYRO離線檢查_0.5.4_20261031.md`
- 同名 `.json`：逐檔結果。
- 測試腳本與 harness：工作區 `tmp\review_20261031\analyze.py`、`replay_driving.c`、`turn_details.py`。
- 全套先前測試日誌：工作區 `tmp\driving_regression_0.5.4.log`。
- 原始 ZIP：`D:\adasmobile\我的雲端硬碟\ADAS document\Mobileye Manual\Fisheye\fisheye module\ME6\review_data_2026-10-31\data_for_review_2026-10-31.zip`。
- ZIP 的 INDEX 有錄製情境、時間、來源；混合 TX/RX 檔須分來源，不能把 ESP32 模擬當 ME8。

重點結果：

- 桌上靜止與速度無效的手動旋轉皆沒有新事件。
- ME8 run2 六個轉彎中，約第 70 秒的一次峰值約 1.49 m/s²、連續約 0.56 秒符合門檻。是離線解除鎖定模型，不是對設備下設定。
- 高架路段產生急加速／急減速／轉彎候選各一筆，但缺影片真值，不能當準確率驗收。
- 9 份 ME6 資料只有低速／靜止，沒有事件不代表一般路速已驗證。

優先待辦（尚未修正）：

1. **缺樣切段重複計次**：一個實際轉彎中間缺資料約 0.8 秒，300 ms 規則會結束舊事件，恢復後又算一筆。要先討論合併／失聯規則；不得用補值假裝缺樣期間有量測。
2. **Er-20 表示法**：0x700 byte3=0x40，代碼位元 0x20；現有 mobileye_error_code 直接十進位輸出 32，與顯示 Er-20 不同。修改前確認相容格式，不要無聲改資料型別。
3. ME6 真實 yaw 的安裝角／偏移、來源識別與 EAL-3587 實車校正。
4. 0.5.4 OTA 成功、重啟版本、兩站收件、Cubi 收件與現存 driving_behavior 的實機證據。
5. 本次程式與文件已納入交接提交；後續提交仍須排除私鑰、token、密碼、原始車輛資料與私有整包 ZIP。output/tmp 保留本機，不因未入 Git 就刪除。

## 9. 編譯與測試

ESP-IDF 5.3.1：`C:\Espressif\frameworks\esp-idf-v5.3.1`。
Python：`C:\Espressif\python_env\idf5.3_py3.11_env\Scripts\python.exe`。

在已初始化的 ESP-IDF PowerShell：

```powershell
Set-Location 'D:\esp\mobileye_wifi'
idf.py build
```

若尚未初始化，在 ESP-IDF 安裝環境下 dot-source `C:\Espressif\frameworks\esp-idf-v5.3.1\export.ps1`。目標是 **esp32s3**，不是舊 ESP-WROOM-32 的 esp32。

主機測試入口 `tests\run_vehicle_tests.cmd`，需 Visual Studio 2022 C 編譯工具環境；先看該腳本再執行。新增測試包括 driving_engine、driving_settings、compact_json、gyro_diag_core；不應跳過原有 OTA、管理、事件與 buffer 回歸。

診斷 receiver 測試在 repo `work\mobileye_server` 執行 `python -m unittest -v test_gyro_diag_server.py`。

新行為重點程式：`main/driving_engine.c/.h`、`driving_settings.c/.h`。整合點：`app_main.c`、`cloud.c`、`network.c`、`event_engine.c/.h`、`event_metrics.h`。診斷：`gyro_diag.c/.h`、`gyro_diag_core.h`。

## 10. OTA、安全與設定保留

### 已確認存在的本機路徑（不包含內容）

- 簽章工具：`D:\esp\mobileye_wifi\tools\ota_sign.py`
- 既有 RSA 簽章私鑰：`D:\esp\mobileye_ota_keys\signing_private.pem`
- 診斷 token header：`D:\esp\mobileye_wifi\main\gyro_diag_private.h`（repo 鏡像也有 ignored 私有檔）。
- 診斷 receiver token 設定：repo `work\mobileye_server\gyro_diag_config_private.json`。

不要貼出這些私有檔內容，不要重新產生私鑰取代原公鑰配對，不要推上 GitHub。

### 最新 OTA 紀錄

| 項目 | 值／證據 |
|---|---|
| 車輛／MAC | EAL-3587／28:84:85:56:8A:EC |
| 使用者最新提供版本 | 0.5.4 |
| 使用者最新提供 sequence | **4**（2026-11-03） |
| 本機舊實機成功紀錄 | 2026-10-14，sequence 2，0.5.0 → 0.5.1，success |
| sequence 4 實機成功證據 | 本次未讀取；待 ota_status／Cubi firmware_version 核對 |
| 下一個序號 | 至少 5，且須大於設備最高已受理值（失敗也計入） |

OTA 只接受目前斗立 matificial 回覆的有效簽章指令，非 CSBUS／Cubi 直接下令。需要本機允許、有效校時、版本遞增、每 MAC sequence 遞增、有效期最長 24 小時、指定 MAC 與 SHA256/size/URL 簽章；重複舊指令不重新執行。

- 先確認公開下載是 HTTP200、固定 Content-Length，無 redirect/chunked/compression，大小與 hash 相符，再簽章。
- 正常網頁 OTA／遠端 OTA／不擦 NVS 的 app 更新保留 Wi-Fi AP 與已存參數。擦除 Flash、重設資料、分區遷移例外。
- user 接受行車中短暫資料中斷，但更新需電源穩定；目前沒有車速禁止更新保護。
- 最新 0.5.4 已發行檔不要原地換內容沿用相同版本/hash。後續修正應新版本，重新編譯與簽章。
- OTA sequence 與 driving_behavior.version 互不相干；改參數只需斗立回覆新參數版本，不必 OTA。

## 11. 現場設定原則

- 首次沒有已存 SSID 才用工廠預設 `CS-BUS-WIFI`；既有保存的 AP 優先。
- 密碼不收錄在本交接，讀本機私有設定或向使用者確認，不要從範例假設。
- 使用者要求：平時直接接預設／已存 AP，要改設定才按 BOOT 約 3 秒開設定熱點。Reset 是重啟，不是清設定。
- 管理可從同區網 IP 或 mDNS 進入；手機熱點可能有用戶隔離／不支援 mDNS，不能保證 `.local` 一定可用。
- 管理 Basic auth + CSRF 保留；既有預設密碼由私下操作說明取得，不放公網。

## 12. Claude 接手後建議順序

1. 先 read-only 查看 git status、目前程式與本交接；保留全部未提交修改。
2. 請使用者／斗立提供 sequence 4 的最新 ota_status，確認版本 0.5.4 是否真的啟動成功，別直接再下 OTA。
3. 核對兩個 ADAS 站與 Cubi 診斷最新收件時間、firmware_version、有效速度／GYRO 與行為參數。
4. 不解除 EAL-3587 的 turn_axis_confirmed；先用正常行車資料確認 ME6 真實 yaw，不能用重播或不同設備校正代替。
5. 與使用者決定缺樣事件合併及 Er-20 格式後，才修改下一版並回歸測試。
6. 使用者已授權本次 GitHub 提交／推送；後續新變更仍先檢查敏感檔，不自動公開私有設定與原始行車資料。

本次交接沒有燒錄、觸發 OTA、修改後台設定或把新參數下發給巴士。
