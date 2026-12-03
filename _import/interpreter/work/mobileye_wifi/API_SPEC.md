# ADAS 介接格式 0.5.2

## 0.5.4 駕駛行為候選版補充

新增次數型code：HARSH_ACCEL_M、HARSH_ACCEL_H、HARSH_DECEL_M、HARSH_DECEL_H、HARSH_TURN。每筆仍只有code及start_time_ms（未校時null），結束後回報一次最高等級，不送count或持續時間。原0.5.2及0.5.1資料欄位不變。斗立新增可選頂層driving_behavior回覆，獨立version遞增，用於三項行為開關與門檻；完整欄位與限制見更新說明_0.5.4.txt。急轉彎預設鎖定，待神盾GYRO軸向實測後遠端turn_axis_confirmed=true啟用。CSBUS不具行為參數更新權。候選版尚未部署或實車驗證，後台需先接受五個新代碼。

現行JSON以斗立_JSON與警報格式_0.5.2.md及JSON_SAMPLE_V2.md為準；0.5.2沿用0.5.1格式，只改Wi-Fi首次連線及搜尋提示。新版待部署，斗立韌體下載服務待驗證；中文code對照及下載架設需求已補入新版文件。下方0.5.0及以前全部為歷史說明，不可當成目前必填欄位。

0.5.1次數事件只傳code/start_time_ms；持續事件不傳ongoing，只保留active_duration_sec（秒）。心跳新增mobileye_error_code與wifi的ssid/bssid/ip/rssi_dbm，無頻率／密碼。已實機完成斗立指令＋Cubi下載的遠端OTA，從0.5.0升級0.5.1並回報success。

兩站HTTPS POST application/json，HTTP200算傳輸成功；HTTP失敗直接丟棄、不重送，斷網不保存、不補傳。每站sample_rate只設定自己的窗口；車號／心跳／OTA只採matificial回覆。CSBus與斗立為ADAS收件站，Cubi只供OTA下載。

## 歷史版本紀錄

0.5.0新增區網／設定AP的HTTP Basic管理認證，預設admin／admin123456；可本地改密碼，不可由斗立JSON重設管理密碼。保留CSRF／來源／Host檢查，管理頁可從區網IPv4或.local登入。管理功能不新增ADAS上傳欄位；0.4.0 ota_status與簽章指令沿用。HTTP帳密不加密，只限可信區網。詳見區網管理操作說明_0.5.0.txt。

0.4.0斗立回覆可新增簽章ota指令；必須本機先啟用遠端OTA、指定MAC、遞增序號、更新版本、有效期、維護授權、受信任HTTPS下載網址與RSA簽章。斗立上傳頂層增加ota_status（版本／授權／狀態／序號／指令／錯誤）。CSBUS不接受OTA指令，也不增加此回報。完整規格见遠端OTA_斗立介接說明_0.4.0.txt；以下0.3.0「後台無OTA權限」為歷史版本說明。

0.3.0新增設定AP內的手動網頁OTA，不改adas.v2上傳格式。後台JSON無OTA更新權限或下載URL欄位。設定頁移除已無作用的跟車門檻；HMW仍依Mobileye原生警報。測試機已完成USB安裝0.3.0，實機OTA仍待驗證。

0.2.4停用HEADWAY_LOW，不再產生或上傳。保留Mobileye原生HMW及取樣跟車秒數／估算車距／前車旗標。headway_threshold_sec舊設定保留相容，不再用於觸發警報；現行事件不傳headway_threshold_sec或min_headway_sec。歷史事件不刪除。

0.2.3只移除上傳JSON的duration_sec，持續型保留active_duration_sec（CAN取樣估算的有效警報累計秒數，排除短暫解除間隔）。內部事件總跨度與合併規則不變；後台不應要求duration_sec必填，同事件採覆蓋更新，不累加秒數。下方adas.v1範例為历史格式。

0.2.2新增sample.front_vehicle_detected，值為true（前車存在）、false（前車不存在）、null（0x700未收到／超過1.5秒或取樣無效）。源自0x700 Byte 2 bit 0，與跟車秒數數值是否有效分開判斷。次數型只傳code/start_time_ms/count；持續型保留ongoing與持續秒數，不傳last_seen_time_ms/end_time_ms/end_reason。完整現行格式見JSON_SAMPLE_V2.md。

0.2.0資料批次改為adas.v2：外層sample_time_ms／sample為當下取樣，data保留窗口內事件，移除車號／長event_id／version／sent_time_ms／除錯計數。完整新格式見JSON_SAMPLE_V2.md；以下adas.v1資料段落僅為歷史說明。接收端必須更新，不以HTTP200代表新格式入庫成功。設定回覆與config_poll保留既有相容方式。

0.1.8已按實際回覆改用頂層sample_rate（各站自己的上傳秒數）；matificial可额外回car_no（車號）、diagno_rate（心跳秒數）。缺值／null／無效值逐欄bypass，沿用最近設定；沒有变化不寫NVS、不加版號。兩站位置可調，只有matificial主機可提供頂層車號／心跳。詳細例子見斗立_實際JSON回覆設定_20261013.md。下方要求全由主站config/version控制為舊格式相容說明。

0.1.7：主站config新增primary_upload_interval_sec／secondary_upload_interval_sec，兩站獨立5..3600秒整數窗口。由同一主站下設定，副站不可套用config。舊upload_interval_sec相容同時設定兩站，但不可與新欄位混用。事件格式不變，批次外層另帶两站實際間隔。
每站1024筆不同事件PSRAM暫存；同ID只留最新版本，快站送出不清慢站。容量滿、斷網或HTTP失敗仍會丟棄，無離線補傳。詳見斗立_雙站頻率設定_20261013.md。

2026-10-13即時模式變更：事件不做Flash保存／斷線補傳／HTTP失敗重送，兩站各嘗試一次。下方舊版的保存、ACK、補傳、退避說明不再適用；JSON欄位與車號／主站config回應仍保留。
start_time_ms是事件開始／心跳取樣時間；sent_time_ms仍僅是批次送出時間。不能只依時間戳去重。同event_id的更高version仍是新的累計快照，不是重送。
RAM短暫批次暫存只供連線期間上傳窗口使用，斷線丟棄。HTTP失敗可能漏掉開始或結束版本，後台不可把收到ongoing就當成永遠持續。

本文件是我們自行定義的韌體接口，不是斗立已確認或既有 TBOX 格式的宣稱。
正式上线前請斗立確認 envelope、回應配置格式、去重、時間 null 的處理。

## HTTP

兩站 HTTPS POST，Content-Type `application/json`，不帶應用層認證。
HTTP **200** 算整批成功；其他狀態（包含其他 2xx）及連線失敗均重送。
不跟隨重新導向；驗證公開 CA 憑證。兩站獨立 pending/ACK。
最多 16 筆/批；每 20 秒開新上傳窗口，有積壓時可分多批追送，失敗每站以 5..300 秒退避。
因此「20 秒」不是保證整個 20 秒只有一次 HTTP；追送時可能多次。
無警報仍送車況（20 秒）及心跳（300 秒），有車況時合併同批。

## 上傳範例

```json
{
  "schema_version": "adas.v1",
  "mac": "AA:BB:CC:DD:EE:FF",
  "message_type": "batch",
  "config_version": 2,
  "sent_time_ms": 1791331200000,
  "data": [{
    "event_id": "AA:BB:CC:DD:EE:FF-0123456789ABCDEF-1",
    "version": 3,
    "code": "PDZ_FRONT",
    "config_version": 2,
    "source_can_id": "0x630",
    "ongoing": false,
    "end_reason": "cleared",
    "time_valid": true,
    "time_source": "device",
    "start_time_ms": 1791331190000,
    "last_seen_time_ms": 1791331192500,
    "end_time_ms": 1791331192500,
    "measurement_type": "duration",
    "duration_sec": 2.5,
    "active_duration_sec": 2.3,
    "start_uptime_ms": 10000,
    "last_seen_uptime_ms": 12500,
    "speed_kph": 40,
    "headway_valid": true,
    "headway_sec": 1.2,
    "estimated_distance_m": 13.3333333333,
    "min_headway_sec": 1.2,
    "can_valid_mask": 31,
    "fault_bits": 0
  }]
}
```

時間為 UTC Unix epoch 毫秒。`sent_time_ms` 與事件时间各自判定有效性。
未校時：事件 `start_time_ms / last_seen_time_ms / end_time_ms=null`，`time_valid=false`，`time_source=server_received_time`。
ongoing 事件的 `end_time_ms=null`；`end_reason=ongoing`。
0 時長短事件仍有效。版本為累計快照，不能把各版本 duration 加總。
次數型事件（FCW、UFCW、PCW及各方向PCW、左右LDW）改為 `measurement_type=count` / `count=1`，不含 duration_sec / active_duration_sec。
同一警報段無論收到多少CAN frame都只算1次；正常接收下沿用最後警報間隔<=3秒合併，超過3秒新ID。CAN資料中斷/重啟等仍依既有結束規則分段。
同一event_id的多個版本、ongoing/final更新及HTTP重送只算一次，不能把每個POST內的count再次加總。
跟車過近和PDZ為持續型。HMW與DEVICE_FAULT維持原持續型，車況/心跳沒有measurement_type/count/duration。
後台以 `mac + event_id` 作 key，只更新較大 `version`，相同/較小版本不得重複入帳。
後台使用網站時間時，第一次收件記錄固定；補傳無法還原未校時事件真實的發生日期。

次數型警報的代表性片段（其餘共同欄位仍保留）：

```json
{
  "event_id": "28:84:85:56:8A:EC-0123456789ABCDEF-1",
  "version": 1,
  "code": "FCW",
  "measurement_type": "count",
  "count": 1,
  "ongoing": false,
  "end_reason": "cleared"
}
```

0.1.1及之前已成功送出的警報JSON不自動回改或重送。後台若統計歷史舊FCW/PCW/LDW/UFCW，仍應依獨立event_id算一次，不可把旧duration當成次數。
Flash事件結構/事件ID/雙站ACK未改動；尚未上傳的舊事件會以新JSON格式送出。

## 欄位與代碼

`speed_kph`：0x760 的速度，availability 不成立/255/來源過期為 null。
`headway_sec`：0x700 的跟車秒數，0.1 秒單位；valid 無效/raw0/raw>99/來源過期為 null。
`estimated_distance_m`：速度 / 3.6 × 跟車秒數，兩者有效才輸出，**是估算不是 Mobileye 實測物體距離**。
`min_headway_sec`：事件期間可取得的最小跟車秒數，無有效樣本則省略。
`HEADWAY_LOW` 另外含 `headway_threshold_sec`，此段採用的固定門檻。

| code | 意義 | 來源 |
|---|---|---|
| HMW | Mobileye 跟車音響警示 | 0x700 |
| HEADWAY_LOW | 自訂門檻跟車過近持續事件 | 0x700 |
| FCW / UFCW | 前碰撞 / 都市前碰撞警示 | 0x700 |
| LDW_LEFT / LDW_RIGHT | 左 / 右偏離 | 0x700 |
| PCW | 主機行人碰撞警示 | 0x700 |
| PCW_LEFT / PCW_RIGHT / PCW_FRONT | Shield 左 / 右 / MOIS 行人碰撞警示 | 0x610 / 0x620 / 0x630 |
| PDZ_LEFT / PDZ_RIGHT / PDZ_FRONT | Shield 左 / 右 / MOIS 危險區行人 | 0x610 / 0x620 / 0x630 |
| DEVICE_FAULT | 主機維護 / fail-safe / 遮蔽 / error | 0x700 |
| VEHICLE_STATE | 車況快照：預設每20秒記錄當下最新有效車速／跟車資訊，非區間平均、非警報 | 0x700 / 0x760 |
| DEVICE_STATUS | 轉譯器心跳／運作狀態：預設每300秒記錄設備運行資訊，非警報 | 設備 |

0.1.4 起不再新增 VEHICLE_STATE，舊離線記錄仍可能補傳；state_interval_sec 保留相容但不生效。警報原始 JSON 欄位不变。
一般查看頁只保留警報與 DEVICE_STATUS；後者依 can_valid_mask != 0 顯示「有收到車輛 CAN」，等於0顯示「未收到車輛 CAN」。有效清單與詳細診斷只供原始資料除錯，不在一般畫面顯示。下方較詳細的顯示建議為舊版方案。

`can_valid_mask`：bit0=700、bit1=760、bit2=610、bit3=620、bit4=630；樣本 1500ms 内有效。
`fault_bits`：bit0=維護、bit1=fail-safe、bit2=遮蔽、bit3=error、bit4=主機資料過期。
end_reason：`cleared / data_lost / monitor_disabled / reboot / ongoing`。
車況/心跳沿用 event_id/version/time 等共同欄位，但沒有 source/ongoing/duration/end 欄位。
心跳另外含 firmware_version、dropped_heartbeat、dropped_state、dropped_event、persistence_errors、upload_interval_sec、heartbeat_interval_sec。
兩種週期資料的 start_time_ms / last_seen_time_ms 為取樣時間；start_uptime_ms 為取樣時自開機起的運行毫秒。null 表示無有效資料或不適用，不是零。
後台建議以 can_valid_mask 顯示「五組 CAN 資料有效／部分 CAN 資料有效／CAN 無有效資料」；部分有效須依實際裝設的鏡頭判斷，不直接視為故障。
fault_bits=0 表示未回報這些主機異常，不代表整個設備所有功能正常；16 表示主機 CAN 資料過期，不是 Mobileye 本體故障。
心跳可能離線補傳，收到心跳不代表設備目前在線；若實作在線判讀，須同時參考取樣、送出與後台收件時間。未校時的舊資料不能據此確定目前在線。
持續事件 version 只保存最近版本，dropped_event 是淘汰記錄數，不是保證精準的獨立事件段數。

## 遠端設定 - 待斗立確認

建議主站 HTTP200 body 可帶：

```json
{
  "config": {
    "version": 3,
    "upload_interval_sec": 20,
    "state_interval_sec": 20,
    "heartbeat_interval_sec": 300,
    "config_poll_interval_sec": 300,
    "headway_threshold_sec": 1.2,
    "merge_ms": 3000,
    "pdz_merge_ms": 500,
    "enabled_mask": 16383
  }
}
```

缺少欄位保留原設定；完整驗證並成功 NVS 保存後才套用，錯誤整包拒絕。
主站需使用 **比裝置 config_version 大** 的 version；本地配網/設定也會遞增，主站應先看上傳的 version。
副站回覆設定一律忽略，避免兩邊衝突。
無資料可上傳時，主站以同 URL 收 `message_type=config_poll`、`data=[]`；這是提案，非既有 API 功能。
不支援後台主動連入 AP 下指令；由設備向外連線取得設定。

| 設定 | 範圍 |
|---|---|
| upload_interval_sec / state_interval_sec | 5..3600，整數 |
| heartbeat_interval_sec / config_poll_interval_sec | 30..3600，整數 |
| headway_threshold_sec | 0.1..9.9，0.1 精度 |
| merge_ms | 100..10000，整數 |
| pdz_merge_ms | 100..3000，整數 |
| enabled_mask | 0..16383，bit0..13 對應事件 enum，不含車況/心跳 |

事件遮罩 bit 順序：HMW、HEADWAY_LOW、FCW、UFCW、LDW_LEFT、LDW_RIGHT、PCW、PCW_LEFT、PCW_RIGHT、PCW_FRONT、PDZ_LEFT、PDZ_RIGHT、PDZ_FRONT、DEVICE_FAULT。
不允許遠端改 Wi-Fi 密碼、後台 URL 或總上傳開關；這些只允許本地配網接口。
HTTP200 即 ACK，即使回應沒有設定或設定無效，該批事件仍算成功。
