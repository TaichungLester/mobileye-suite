# ADAS JSON 與警報格式說明

韌體 0.5.1　更新日期 2026-10-14

本文件供斗立與CSBus確認現行JSON及警報規則。已完成遠端OTA實測，新欄位入庫仍需後台核對。

## 一 上傳方式

斗立：https://www.matificial.com/Api_Adas_ScheTime.aspx

CSBus：https://www.csbus.com.tw/Api_Adas_ScheTime.aspx

兩站HTTPS POST application/json，不帶應用層認證。HTTP200為傳輸成功，不代表欄位已入庫。失敗丟棄、不重送；斷網不保存、不補傳。Cubi只供OTA下載，不是第三個ADAS站。

## 二 批次與取樣

```json
{
  "schema_version": "adas.v2",
  "mac": "28:84:85:56:8A:EC",
  "message_type": "batch",
  "config_version": 14,
  "sample_time_ms": 1791850800000,
  "sample": {
    "front_vehicle_detected": true,
    "speed_kph": 60,
    "headway_sec": 1.2,
    "estimated_distance_m": 20,
    "fault_bits": 0
  },
  "data": [
    {"code": "FCW", "start_time_ms": 1791850750000},
    {"code": "HMW", "start_time_ms": 1791850770000,
     "active_duration_sec": 9.5}
  ]
}
```

sample_time_ms為當下車況取樣的Unix毫秒時間，start_time_ms為事件開始或心跳產生時間；都不是HTTP送出時間，未校時傳null。網站收件時間不能還原真正事件起始時間。

front_vehicle_detected是0x700前車旗標，可在未顯示跟車數字時為true。跟車數值無效時headway_sec為null；estimated_distance_m為車速÷3.6×跟車秒數的估算，不是感應器量距。無事件仍傳sample且data=[]。

## 三 警報格式

| 類型 | code | 上傳欄位 |
|---|---|---|
| 次數型 | FCW、UFCW、LDW_LEFT、LDW_RIGHT、PCW及其LEFT／RIGHT／FRONT方向 | code、start_time_ms |
| 持續型 | HMW、PDZ_LEFT、PDZ_RIGHT、PDZ_FRONT | code、start_time_ms、active_duration_sec |
| 故障事件 | DEVICE_FAULT | code、start_time_ms、active_duration_sec、fault_bits |

不傳count、ongoing、duration_sec、last_seen_time_ms、end_time_ms或end_reason。HEADWAY_LOW停用，HMW採Mobileye原生警報。

active_duration_sec單位為秒，依CAN取樣累計條件成立的時間，不包含合併中的短暫解除間隔，不是攝影機內部精確計時。一般事件間隔不超過3秒合併，PDZ不超過0.5秒合併。

後台按mac＋code＋start_time_ms識別事件，採較新sample_time_ms覆蓋，不累加秒數。次數型一筆代表一次；移除ongoing後不能判定是否已結束。start_time_ms=null時不能可靠去重。

每站1024筆PSRAM暫存，最多16筆一批；拆批重複同sample/sample_time_ms，車況按mac＋sample_time_ms去重。

## 四 心跳與錯誤碼

```json
{
  "code": "DEVICE_STATUS",
  "start_time_ms": 1791850800000,
  "can_received": true,
  "mobileye_error_code": 20,
  "wifi": {
    "ssid": "IPHONE",
    "bssid": "9E:9D:FE:41:2F:93",
    "ip": "172.20.10.6",
    "rssi_dbm": -40
  }
}
```

| 欄位 | 定義 |
|---|---|
| can_received | 心跳產生時五組目標CAN至少一組於1.5秒內收到，不保證速度有效 |
| mobileye_error_code | 0x700 Byte3 bit0=0取bits7至1；無錯誤傳0；0x700未收到或過期傳null |
| wifi.ssid | 目前連接的AP名稱 |
| wifi.bssid | AP無線介面MAC；外層mac仍是轉譯器MAC |
| wifi.ip | 轉譯器取得的區網IPv4，重連可能改變，不是外網IP |
| wifi.rssi_dbm | 接收Wi-Fi訊號強度，負數越接近0越強，不等於網速 |

Wi-Fi欄位在上傳前查詢，不是事件發生時網路狀態；無有效連線／IPv4時四欄皆null。不傳frequency_mhz或密碼。心跳跟隨各站窗口送出。

fault_bits不是ER編號；bit0至4依序為維護、failsafe、遮蔽、error、主機CAN過期。ER20採Mobileye原始碼，不因速度缺失自行推算。

## 五 後台回覆

```json
{"sample_rate": 60, "diagno_rate": 300, "car_no": "ABC-1234"}
```

sample_rate為各站自己的取樣／上傳間隔，5至3600整數秒。只有matificial的diagno_rate可設定心跳（30至3600秒）、car_no可設定車號；車號不上傳。缺值／null／無效值逐欄略過，沿用最近設定。示例不是強制預設。

只有送斗立的頂層會增加ota_status，含firmware_version、enabled、state、sequence、command_id、target_version、error。

## 六 遠端更新與現場設定

斗立HTTP200最外層加ota物件，原設定欄位可保留。回覆完整離線簽章JSON，不可改ota任何欄位。僅接受已設定matificial來源；CSBus及Cubi不能觸發更新。

遠端OTA須指定MAC、更新版本、遞增序號、最多24小時期限及停車維護授權；设备本機启用且本次開機完成SNTP才執行。完成後移除ota，重複指令會略過；失敗也消耗序號，不自動重試。

已測下載位置：https://lestercubi.tailbd3f34.ts.net/firmware/mobileye_wifi_0.5.1.bin

下載須HTTP200、固定正確Content-Length、不重導或chunked。0.5.1已安裝後，下次須更高版本。完整簽章規格見遠端OTA_斗立介接說明_0.5.1.txt。

首次無SSID時自動開ADAS_XXXXXX設定AP，Wi-Fi密碼adas123456；開http://192.168.4.1/，管理admin/admin123456。已連區網可用模組IPv4或.local；BOOT長按3秒重開AP，RESET不清設定。管理HTTP不加密，不公開80埠；Wi-Fi及管理密碼分開。

2026-10-14：0.5.0經斗立sequence=2指令從Cubi下載0.5.1，回報success，設定及區網登入保留，兩站HTTP200。新欄位入庫、實車、更新斷電／失敗回滾尚待確認。
