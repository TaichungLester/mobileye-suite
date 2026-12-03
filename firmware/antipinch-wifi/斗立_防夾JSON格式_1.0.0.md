# 二代防夾閘道 JSON 格式說明

韌體 antipinch_wifi 1.0.0　草案 2026-11-04

本文件供斗立與 CSBus 核對防夾閘道的上傳內容。上傳方式、心跳、後台回覆與遠端 OTA 都沿用 Mobileye 轉譯器（mobileye_wifi 0.5.x）的 adas.v2 規則，只有下列內容不同。**`ANTIPINCH_FAULT` 與 `device_type` 為新增欄位，需斗立確認可入庫。**

## 一 裝置與上傳

- 防夾閘道是**獨立模組**，有自己的 MAC，與同車 Mobileye 轉譯器分開上傳。後台請以 MAC 綁定到同一台車。
- 上傳網址相同：
  - CSBus：`https://www.csbus.com.tw/Api_Adas_ScheTime.aspx`
  - 斗立：`https://www.matificial.com/Api_Adas_ScheTime.aspx`
- HTTPS POST `application/json`，不帶認證。HTTP 200 為傳輸成功；失敗丟棄、不重送；斷網不保存、不補傳。
- 外層新增 `"device_type": "antipinch"`，方便和轉譯器（無此欄位）區分。

## 二 資料來源

二代防夾 CAN：ID `0x18FFA1D9`（29-bit）、250 kbit/s、DLC 8、約 50 ms 一次。閘道只聽不發，不影響車身 CAN。

| 位置（從 1 起算） | 意義 |
|---|---|
| Byte 1 Bit 2 | 系統錯誤：1 = 兩顆鏡頭任一失效 |
| Byte 7 Bit 1～4 | CAN Counter，00→0F 循環 |

## 三 批次與取樣

```json
{
  "schema_version": "adas.v2",
  "mac": "28:84:85:00:00:01",
  "device_type": "antipinch",
  "message_type": "batch",
  "config_version": 3,
  "sample_time_ms": 1793347200000,
  "sample": {
    "antipinch_online": true,
    "antipinch_fault": false,
    "fault_bits": 0
  },
  "data": [
    {"code": "ANTIPINCH_FAULT", "start_time_ms": 1793347150000,
     "active_duration_sec": 12.5, "fault_bits": 1}
  ]
}
```

| sample 欄位 | 定義 |
|---|---|
| antipinch_online | 1.5 秒內有收到防夾 CAN |
| antipinch_fault | 鏡頭失效或防夾程式停擺；防夾 CAN 過期時為 **null**（未知，不可當成正常） |
| fault_bits | 見下表 |

| fault_bits | 意義 |
|---|---|
| bit0 (1) | 鏡頭失效（Byte 1 Bit 2 = 1） |
| bit1 (2) | 防夾程式停擺：CAN 還在送，但 Counter 連續 5 包不變 |
| bit4 (16) | 防夾 CAN 過期（1.5 秒沒收到），與轉譯器 16 = 主機 CAN 過期同義 |

無事件時仍送 sample，`data=[]`。時間欄位規則與轉譯器相同：未校時傳 null。

## 四 警報格式

| code | 中文說明 | 紀錄方式 |
|---|---|---|
| ANTIPINCH_FAULT | 二代防夾故障（鏡頭失效或程式停擺） | 持續型＋fault_bits |
| DEVICE_STATUS | 設備心跳狀態 | 週期狀態，非警報 |

- `ANTIPINCH_FAULT` 帶 `code`、`start_time_ms`、`active_duration_sec`、`fault_bits`。fault_bits 為事件期間出現過的所有故障位元（例如先鏡頭失效、後來又停擺 = 3）。
- 故障解除超過 3 秒才算結束；3 秒內再發生併為同一筆。
- 防夾 CAN 中斷時，進行中的事件會結束（不跨斷訊期間累計），斷訊本身由 sample 的 `antipinch_online=false`、`fault_bits=16` 與心跳 `can_received=false` 表示，不另產生事件。
- 後台去重規則同轉譯器：`mac + code + start_time_ms`，較新 sample_time_ms 覆蓋，不累加秒數。

## 五 心跳

```json
{
  "code": "DEVICE_STATUS",
  "start_time_ms": 1793347200000,
  "can_received": true,
  "can_frames": 72000,
  "counter_skips": 0,
  "wifi": {"ssid": "CS-BUS-WIFI", "bssid": "9E:9D:FE:41:2F:93", "ip": "172.20.10.6", "rssi_dbm": -40}
}
```

| 欄位 | 定義 |
|---|---|
| can_received | 心跳產生時 1.5 秒內有收到防夾 CAN |
| can_frames | 開機後累計收到的防夾 CAN 包數 |
| counter_skips | 開機後 Counter 跳號次數（掉包）；偶爾增加屬正常，持續增加表示線路或匯流排問題 |
| wifi | 同轉譯器 |

不帶 `mobileye_error_code`。

## 六 後台回覆與遠端 OTA

與轉譯器完全相同：

- 各站 `sample_rate`（5～3600 秒）設定該站上傳間隔；只有斗立的 `diagno_rate`（30～3600 秒）、`car_no` 生效。
- 斗立回覆的 `ota` 物件使用同一套離線簽章流程，依 MAC 個別下發，最長 24 小時有效、序號遞增。
- 防夾韌體檔名 `antipinch_wifi_<版本>.bin`。韌體會檢查檔案內的專案名稱，**轉譯器的 mobileye_wifi.bin 無法裝到防夾模組，反之亦然**。下發時請確認 MAC 對應的是哪一種模組。
- 只有斗立送件的頂層會帶 `ota_status`。

## 七 待斗立確認

1. 後台是否能以 MAC 將防夾模組綁到與轉譯器相同的車？
2. 新 code `ANTIPINCH_FAULT` 與外層 `device_type` 是否可入庫？
3. 心跳新增的 `can_frames`、`counter_skips` 是否可保存（或可忽略）？
4. 防夾模組是否也依 MAC 個別回覆 `sample_rate`／`diagno_rate`／`car_no`？
