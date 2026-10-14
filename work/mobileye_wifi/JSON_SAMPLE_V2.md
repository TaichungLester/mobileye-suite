# 事件與當下車況取樣 精簡格式

韌體0.5.1，資料批次格式adas.v2。HEADWAY_LOW已停用，不再產生或上傳；保留Mobileye原生HMW及取樣跟車秒數／估算車距／前車旗標。次數型不傳count，持續型不傳ongoing、duration_sec；新增心跳mobileye_error_code及wifi。詳見「需求整合與JSON_0.5.1.txt」。

新增 sample.front_vehicle_detected：0x700 Byte 2 bit 0（Headway Valid／CIPV 有效旗標），獨立於跟車數值。true＝偵測到本車行進路徑上的前車；false＝有效且新鮮的0x700顯示未偵測到前車；null＝0x700未收到／已超過1.5秒，或取樣快照失效。只收到其他CAN ID時也不能當成false。

偵測到前車但跟車數值為0／超出有效範圍時，front_vehicle_detected=true，headway_sec與estimated_distance_m為null。畫面僅有小綠車、不顯示數字時，若CAN仍有有效數值則照常傳數值，不以顯示器2.5秒顯示門檻裁切。不新增警報事件、不修改跟車過近觸發規則。

各站的sample_rate為取樣週期秒數：到期讀取最新有效CAN車況，與期間內所有不同事件一起POST。事件ID只留在模組內部供兩站暫存合併，對外不傳長ID或version。短警報即使取樣前已解除，仍在data回傳。

- sample_time_ms：本次真正讀取車況快照的Unix毫秒時間，不是事件發生或HTTP送出時間。快照以CAN接收任務約20ms更新的最新資料為來源，沒有直接向Mobileye發讀取請求。來源超過1.5秒無有效資料即無效。
- sample：該次取樣車速speed_kph、跟車headway_sec、估算距離estimated_distance_m及主機fault_bits。不代表警報開始時的車況。
- data：窗口內警報／心跳。次數型（FCW/UFCW/LDW/PCW）僅帶code、start_time_ms。持續型（HMW、PDZ各方向、DEVICE_FAULT）保留code、start_time_ms、active_duration_sec；不傳count、ongoing、duration_sec、last_seen_time_ms、end_time_ms、end_reason。active_duration_sec單位為秒，是CAN取樣估算的有效警報累計時間，排除短暫解除間隔。DEVICE_FAULT另有fault_bits。後台同一段事件以覆蓋更新處理，不累加秒數；無法由精簡格式判定是否已結束。
- 無事件也送sample且data=[]。diagno_rate仍是心跳產生週期，DEVICE_STATUS帶code、start_time_ms、can_received、mobileye_error_code及wifi，跟隨各站取樣批次送出。錯誤碼為心跳產生時0x700 Byte3的有效原始碼（無錯誤0、資料過期null）；wifi是在上傳前查詢的ssid／bssid／ip／rssi_dbm，不傳頻率或密碼。
- 車號、event_id、version、sent_time_ms、運行毫秒、source_can_id、dropped等除錯計數不再傳。MAC與外層config_version保留，null仍代表未知，不能當作零。
- 每站1024筆事件PSRAM，同ID只取最新版本。超過16筆分批時會重複相同sample與sample_time_ms；後台車況取樣按mac+sample_time_ms去重，不能把每個拆批當新取樣。
- 警報依mac+code+start_time_ms識別同一段，採較新的sample_time_ms快照覆蓋，不能重複累加count或duration。不同代碼同時發生須保留。
- 未校時事件時間為null時，沒有事件ID就不能可靠去重。Cubi將這些記錄分別保留，避免把不同事件誤合併，但可能重複；不能聲稱可準確計次。網站收件時間不還原真實事件日期。
- 兩站取樣時間各自獨立。HTTPS順序處理或逾時可能延後取樣／送出，不保證精準硬即時週期；sample_time_ms始終是實際取樣時點。斷網不保存、不補傳；失敗單次丟棄。
- 頂層sample_rate回覆仍只設定自己的站，只有matificial的car_no／diagno_rate控制模組車號／心跳。車號仍在模組保存，但不出現在上傳JSON。config_poll仍使用adas.v1、data=[]，不是事件或取樣記錄。

## 完整範例

以下為合成測試資料。FCW在取樣前已結束，事件時間早於取樣時間；目前車況為60km/h、跟車1.2秒，估算車距20m。

```json
{
  "schema_version": "adas.v2",
  "mac": "28:84:85:56:8A:EC",
  "message_type": "batch",
  "config_version": 13,
  "sample_time_ms": 1791850800000,
  "sample": {
    "front_vehicle_detected": true,
    "speed_kph": 60,
    "headway_sec": 1.2,
    "estimated_distance_m": 20,
    "fault_bits": 0
  },
  "data": [
    {
      "code": "FCW",
      "start_time_ms": 1791850750000
    }
  ]
}
```

estimated_distance_m仍是車速÷3.6×跟車秒數的估算值，不是感應器直接量距。fault_bits bit0..4依序為維護、fail-safe、遮蔽、error、主機CAN資料過期；16不代表Mobileye本體故障。
