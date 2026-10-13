# 事件與當下車況取樣 精簡格式

韌體0.2.0，資料批次格式adas.v2。屬破壞性格式變更，請接收端更新後再燒錄上線。與舊版adas.v1區分，舊格式不自動套用新欄位。

各站的sample_rate為取樣週期秒數：到期讀取最新有效CAN車況，與期間內所有不同事件一起POST。事件ID只留在模組內部供兩站暫存合併，對外不傳長ID或version。短警報即使取樣前已解除，仍在data回傳。

- sample_time_ms：本次真正讀取車況快照的Unix毫秒時間，不是事件發生或HTTP送出時間。快照以CAN接收任務約20ms更新的最新資料為來源，沒有直接向Mobileye發讀取請求。來源超過1.5秒無有效資料即無效。
- sample：該次取樣車速speed_kph、跟車headway_sec、估算距離estimated_distance_m及主機fault_bits。不代表警報開始時的車況。
- data：窗口内警報／心跳。每筆保留start_time_ms、last_seen_time_ms、end_time_ms、ongoing及end_reason。次數型只帶count=1；持續型帶duration_sec及active_duration_sec；HEADWAY_LOW另保留min_headway_sec與當段headway_threshold_sec。DEVICE_FAULT另有fault_bits。
- 無事件也送sample且data=[]。diagno_rate仍是心跳產生週期，DEVICE_STATUS只帶code、start_time_ms及can_received，跟隨各站取樣批次送出。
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
    "speed_kph": 60,
    "headway_sec": 1.2,
    "estimated_distance_m": 20,
    "fault_bits": 0
  },
  "data": [
    {
      "code": "FCW",
      "start_time_ms": 1791850750000,
      "last_seen_time_ms": 1791850751000,
      "end_time_ms": 1791850751000,
      "ongoing": false,
      "end_reason": "cleared",
      "count": 1
    }
  ]
}
```

estimated_distance_m仍是車速÷3.6×跟車秒數的估算值，不是感應器直接量距。fault_bits bit0..4依序為維護、fail-safe、遮蔽、error、主機CAN資料過期；16不代表Mobileye本體故障。
