# Mobileye ME8 Output Monitor System v0.3

這是一套 Windows 圖形化監看工具，依附件的 ME8 Standard Output Protocol、Extended/Open Protocol 與 DBC 檔解碼。

## 已實作功能

- **總覽儀表板**：車速、Headway、TSR、Objects/Hazards 數量、CIPV、FCW/PCW/LDW/HMW/SLI/Failsafe/Tamper。
- **道路圖形視窗**：繪製 Host/Adjacent lanes、Objects 與 Hazards 的前方及左右位置。
- **Objects**：最多 12 個物件，顯示類別、距離、車道、尺寸、速度、運動狀態、燈號等。
- **Hazards**：最多 4 個障礙物，顯示存在機率、距離、位置、寬、高與標準差。
- **Lanes**：Host 與 Adjacent lane 的 Confidence、Type、View Range、C0-C3。
- **Standard Protocol**：0x700、0x760、0x727。
- **Failsafe/System**：0x690、0x410-0x413、各 Header。
- **Raw CAN**：最新 CAN ID、資料、數量、估計頻率及最近 frames。
- **Signal Browser**：可搜尋所有已解碼 signals。
- **多視窗**：道路圖形、Objects、Raw CAN 可另開獨立視窗。
- **匯出**：目前解碼狀態可輸出 JSON。

## 支援資料來源

1. **離線文字檔重播**：支援附件範例格式：

   ```text
   id = 700, len = 8, data = 0 0 0 1 21 1 0 0, flags = 0, timestamp = 96.556
   ```

   大型 Log 採逐行串流解析，不需先將整份檔案載入記憶體；開啟後會立即開始重播，進度依已讀取的檔案容量顯示。

   勾選工具列的「循環重播」後，讀到檔案結尾會自動從頭繼續；取消勾選後，會在目前這一輪結束時停止。

2. **即時 Tail 文字檔**：EyeCAN 軟體持續將 CAN 寫入 `.log` 時，本程式可同步追蹤新增內容。
3. **Python-CAN / USB-CAN 即時接收**：支援 `slcan`、`pcan`、`vector`、`kvaser`、`socketcan`、`virtual`。
4. **序列埠文字模式**：若 EyeCAN 從 COM Port 輸出與範例相同的文字行，可直接解析。

> 程式是唯讀監看工具，不會傳送 CAN frame。

> **安全警告：本程式僅供開發、測試與資料監看，不可作為車輛安全控制、駕駛決策或警示系統的依據。**

## 安裝位置

建議將整個資料夾解壓縮到：

```text
D:\adasmobile\我的雲端硬碟\ADAS document\Mobileye Manual\Mobileye8 connect\document\All protocols\程式\ME8_Output_Monitor_System
```

ChatGPT 無法直接寫入你的 D: 磁碟，因此需自行解壓縮或複製到該位置。

## 安裝與啟動

1. 安裝 Python 3.11 或 3.12，安裝時勾選 **Add Python to PATH**。
2. 執行 `install_windows.bat`。
3. 執行 `run_windows.bat`。
4. 先用「開啟 Log」載入 `samples\Ford_test_excerpt.log` 驗證畫面。

虛擬環境會安裝在 `%USERPROFILE%\.me8_output_monitor\.venv`，避免把大量套件同步到雲端硬碟，並避開 Microsoft Store Python 的 AppData 路徑重導向及中文深層路徑問題。

## EyeCAN 即時連線方式

### A. 最容易驗證：Tail Log

EyeCAN 原程式若可持續記錄文字檔：

1. EyeCAN 開始 recording。
2. ME8 Monitor 選「Tail Log」。
3. 選取正在寫入的 `.log`。
4. 選「否」，從檔案目前結尾開始讀取。

### B. EyeCAN 顯示為 COM Port / SLCAN

- Interface：`slcan`
- Channel：例如 `COM3`
- CAN bitrate：ME8 預設常見為 `500000`，仍應以實際安裝設定為準。
- Serial baud：依 EyeCAN driver 設定。

### C. EyeCAN 專用 SDK/DLL

目前附件沒有 EyeCAN SDK、DLL、header 或 API 範例，因此無法保證以專用 API 直接開啟硬體。如果 EyeCAN 不是 SLCAN、PCAN、Vector、Kvaser 或文字輸出，請提供以下任一項：

- EyeCAN SDK/DLL
- C/C++/C# 範例程式
- 裝置管理員顯示名稱與 driver
- EyeCAN 軟體的 live export / pipe / socket 說明

之後可在 `me8_monitor\sources.py` 增加專用 adapter。

## DBC

`dbc` 資料夾已放入附件的 9 個 DBC：

- AfterMarket.dbc
- AfterMarket TSR_727only.dbc
- CarInfo.dbc
- SeeQInfo_EyeQ4.dbc
- opObjects.dbc
- opHazards.dbc
- opLanesHost.dbc
- opLanesAdjacent.dbc
- opFailsafes.dbc

程式啟動時會自動載入。

## General Object 說明

`Object_Class = 5` 顯示為 **General Object**，程式以黃色標示。這不等於系統已確認物體是三角錐或紙箱；ME8 CAN output 沒有這兩種獨立分類值。Hazards 也主要輸出位置、尺寸及存在機率。

## 建立 EXE（選用）

安裝完成後執行 `build_exe_optional.bat`，產生檔案位於：

```text
dist\ME8_Output_Monitor\
```

## 已知限制

- 道路視圖是依 CAN 座標與 lane polynomial 繪製的示意圖，不是攝影機影像疊圖。
- DBC 與文件可能隨韌體更新；實際 signal 應以該台 ME8 韌體及啟用 protocol 為準。
- 直接 EyeCAN hardware access 仍取決於實際 driver/API。
