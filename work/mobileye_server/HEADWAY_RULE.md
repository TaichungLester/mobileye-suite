# 跟車過近後台統計規則（測試版）

只對 HEADWAY_LOW 套用，不改 HMW 或其他警報。轉譯器保留全部原始事件，後台分類、不刪除。

- 判斷欄位：active_duration_sec（有效過近取樣累計），門檻 >= 2.0秒。
- ongoing=false 且不足2秒：短暫跟車過近，保留但不納入跟車過近統計。
- ongoing=false 且達2秒：納入統計，以MAC+event_id算一段。
- ongoing=true：觀察中，待結束再統計。
- 缺少active_duration_sec：有效時間未知，不用duration_sec代替、不納入統計。
- 同ID只採最高version，重送／較舊版本不得新增次數。min_headway_sec為該段警報成立時有效取樣的最小值。
- 畫面的跟車過近時間採active_duration_sec；原duration_sec包含容許合併間隔，僅在原始JSON保留。

此門檻只降低短暫過近對統計的影響，不能識別插車或判定駕駛責任，亦不是違規判定標準。
已於Cubi接收程式0.1.4實作；斗立若採用，需在其後台自行實作同樣規則。裝置韌體不需改動。
