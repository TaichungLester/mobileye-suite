# ADAS JSON 與警報格式說明

韌體 0.5.2　更新日期 2026-10-20

本文件供斗立與CSBus核對上傳JSON、警報、心跳及設定回覆。0.5.2只調整首次Wi-Fi連線與搜尋提示，JSON沿用0.5.1，後台不需因本版更改接收欄位。0.5.2已完成編譯及主機測試，尚未部署現場巴士；前版0.5.1已完成遠端OTA實測。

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

| code | 中文說明 | 紀錄方式 |
|---|---|---|
| FCW | 前向碰撞警示 | 次數型 |
| UFCW | 市區／低速前向碰撞警示 | 次數型 |
| LDW_LEFT | 左側車道偏離警示 | 次數型 |
| LDW_RIGHT | 右側車道偏離警示 | 次數型 |
| PCW | Mobileye主機行人碰撞警示 | 次數型 |
| PCW_LEFT | 左側行人碰撞警示 | 次數型 |
| PCW_RIGHT | 右側行人碰撞警示 | 次數型 |
| PCW_FRONT | 前方／MOIS行人碰撞警示 | 次數型 |
| HMW | 跟車距離警示（Mobileye原生） | 持續型 |
| PDZ_LEFT | 左側行人危險區警示 | 持續型 |
| PDZ_RIGHT | 右側行人危險區警示 | 持續型 |
| PDZ_FRONT | 前方／MOIS行人危險區警示 | 持續型 |
| DEVICE_FAULT | 主機設備異常警示 | 持續型＋故障旗標 |
| DEVICE_STATUS | 設備心跳狀態 | 週期狀態，非警報 |

中文只供顯示及閱讀，實際JSON的code仍使用上表英文代碼，不把中文串入code值。次數型只帶code、start_time_ms；持續型另帶active_duration_sec，DEVICE_FAULT再帶fault_bits。DEVICE_STATUS的完整欄位見第四節。

PCW來自0x700主機，LEFT／RIGHT／FRONT方向分別對應0x610／0x620／0x630；前方0x630為本專案MOIS配置。DEVICE_FAULT涵蓋維護、failsafe、遮蔽或錯誤旗標，不是直接的ER編號；ER碼另由心跳mobileye_error_code提供。

不傳count、ongoing、duration_sec、last_seen_time_ms、end_time_ms或end_reason。HEADWAY_LOW停用，HMW採Mobileye原生警報。

active_duration_sec單位為秒，依CAN取樣累計條件成立的時間，不包含合併中的短暫解除間隔，不是攝影機內部精確計時。一般事件間隔不超過3秒合併，PDZ不超過0.5秒合併。

後台按mac＋code＋start_time_ms識別事件，採較新sample_time_ms覆蓋，不累加秒數。次數型一筆代表一次；移除ongoing後不能判定是否已結束。start_time_ms=null時不能可靠去重。

每站1024筆PSRAM暫存，最多16筆一批；拆批重複同sample/sample_time_ms，車況按mac＋sample_time_ms去重。

count=1不再傳送，後台按不同事件筆數計次；持續型只保留有效警報累計秒數。所有例子均為格式示例，不代表本次實車收件。

## 四 心跳與錯誤碼

```json
{
  "code": "DEVICE_STATUS",
  "start_time_ms": 1791850800000,
  "can_received": true,
  "mobileye_error_code": 20,
  "wifi": {
    "ssid": "CS-BUS-WIFI",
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

config_version是模組設定的內部版號，不是韌體版本，也不需要斗立在sample_rate格式中回傳version。後台以裝置MAC綁定車牌與客戶；模組不回傳車號。config_poll為設定詢問，沿用adas.v1、data=[]，不含sample，不能當成新警報或車況。

## 六 遠端更新

斗立HTTP200最外層加ota物件，原設定欄位可保留。回覆完整離線簽章JSON，不可改ota任何欄位。僅接受已設定matificial來源；CSBus及Cubi不能觸發更新。

遠端OTA須指定MAC、更新版本、遞增序號、最多24小時期限及停車維護授權；設備本機啟用且本次開機完成SNTP才執行。完成後移除ota，重複指令會略過；失敗也消耗序號，不自動重試。

韌體可放在斗立HTTPS主機，不必經過Cubi。0.5.2已允許www.matificial.com與matificial.com；若改用其他子網域／主機，須先確認或更新韌體白名單。斗立架設需求及待確認資訊見第八節。

下載須HTTP200、固定正確Content-Length、不重導或chunked。目標版本須高於模組目前版本；已安裝0.5.2的設備不能再以遠端OTA重裝0.5.2。

下例僅示意回覆結構，含占位值、無有效簽章，不能直接下發。網址是建議位置，尚未由斗立確認或上架；需先部署並驗證，再由韌體提供方產生完整簽章JSON。斗立只按MAC選擇並原樣回覆，不能自行修改ota任何值或取得簽章私鑰。

```json
{
  "sample_rate": 60,
  "diagno_rate": 300,
  "ota": {
    "command_id": "release_052_car001",
    "sequence": 3,
    "target_mac": "28:84:85:56:8A:EC",
    "version": "0.5.2",
    "url": "https://www.matificial.com/firmware/mobileye_wifi_0.5.2.bin",
    "size": 1150352,
    "sha256": "67b2cfb106a60d9deb1dca16ce93cba02d090abc40560cbbfb27905b4878a83a",
    "expires_time_ms": 1792500000000,
    "maintenance": true,
    "signature": "由韌體提供方離線產生的完整簽章"
  }
}
```

ota_status為模組上傳給斗立的更新狀態，不是斗立的下發指令。state可能為idle、queued、downloading、pending_boot、success、failed、rolled_back；請以firmware_version與state=success確認完成，不只看HTTP200。失敗可由error查原因；重新下發需更高序號及新簽章。

## 七 現場連線與驗收

0.5.2新機首次通電直接嘗試連接CS-BUS-WIFI，使用建置時預先填入的密碼，不自動開啟ADAS_XXXXXX設定熱點。連不上會持續重連，也不自行開啟設定熱點；已有保存設定的設備仍使用最近的Wi-Fi，不被預設值覆蓋。Wi-Fi名稱／密碼不能透過sample_rate等後台JSON修改。

需要換AP時，等模組正常啟動後長按BOOT約3秒，手機連ADAS_XXXXXX（MAC後六碼），設定熱點密碼adas123456；瀏覽器開http://192.168.4.1/，管理帳密預設admin／admin123456。選擇或手動輸入新AP名稱／密碼，測試連線成功才保存。完成後RESET或重新供電，會只連最近保存的Wi-Fi；RESET不清除設定。已更改管理密碼者使用自己的密碼。

同區網可用模組取得的IPv4管理；adas-xxxxxx.local依賴mDNS，部分AP的用戶端隔離／VLAN可能阻擋。不要只因.local無法連線就判斷上傳失敗。管理HTTP不加密，不對外公開80埠；Wi-Fi密碼與管理密碼不同。

斗立驗收請核對指定MAC的最新網站收件時間與sample_time_ms、心跳中的巴士AP名稱、can_received及mobileye_error_code。Wi-Fi正常不代表CAN有效；can_received=true也不保證速度有效。資料過期為null，不可當作0。records=0的批次仍有sample，不能視為沒有車況。

2026-10-14：0.5.0經斗立sequence=2指令從Cubi下載0.5.1，回報success，設定及區網登入保留。2026-10-20 USB觀察期間兩站均回HTTP200；模組移到巴士後的最新收件與欄位入庫仍需斗立核對。0.5.2現場首次連線／BOOT流程與更新斷電／失敗回滾尚待實機驗證。

## 八 斗立韌體下載服務需求

請斗立先提供下列資訊，確認後我們再製作有效的OTA簽章指令；既有ADAS上傳網址及sample_rate／diagno_rate回覆不必改動。

| 需確認項目 | 斗立需提供或確認 |
|---|---|
| 正式下載網址 | 完整HTTPS網址；限www.matificial.com或matificial.com |
| 網路及存取 | 可直接GET；不需登入、Cookie、Authorization或轉址 |
| 回應內容 | HTTP200原始.bin與正確Content-Length，不回JSON／HTML／ZIP |
| 傳輸方式 | 公開CA有效憑證；不chunked／壓縮，完整下載不超過120秒 |
| 發送控制 | 依MAC逐台開放停車維護，不共用單機指令 |
| 結果查詢 | 查最新ota_status／error／收件時間，成功後移除ota |

我們交付應用.bin、版本、大小、SHA256及每MAC簽章JSON；斗立不需原始碼、bootloader、分區檔或私鑰。

本次0.5.2檔案大小1150352 bytes，SHA256如下；重編或換檔需重新核對及簽章。

67b2cfb106a60d9deb1dca16ce93cba02d090abc40560cbbfb27905b4878a83a

先確認網址、上架、外網比對，再簽章回覆。簽章綁定網址及檔案，不可事後修改；最長24小時有效，失敗需更高序號的新指令。

多車可共用.bin，但每MAC須獨立簽章。設備需先本機啟用遠端OTA並完成SNTP，斗立JSON不能代為授權。

先停車測一顆，查firmware_version=0.5.2及state=success、設定與上傳正常後再批量。斗立下載仍待驗證，先前成功實測採Cubi下載。

.bin含車上Wi-Fi設定，需受控交付，不提供私鑰。下載登入／自訂標頭認證目前不支援，若需要請先討論。
