# 後台連線測試 2026-10-07

## 電腦端 API 測試

以 HTTPS / 憑證驗證 / application/json，向雙後台各 POST 一筆相同 DEVICE_STATUS 測試心跳。
不是 FCW/PDZ 等警報，包含 `test_mode=true`、`test_origin=pc_api_probe_not_esp32`。
標記未經後台確認會自動排除統計，請斗立將此筆視為測試資料。

- MAC：`28:84:85:56:8A:EC`
- event_id：`28:84:85:56:8A:EC-TEST-e230fa7e7e094d96a1888c8de56c8737`
- sent_time_ms：`1791352604534`
- CSBus：HTTP200，Content-Type `text/html; charset=utf-8`，body `30`，約 0.19 秒。
- Matificial：HTTP200，Content-Type `text/html; charset=utf-8`，body `30`，約 0.19 秒。

依目前規則 HTTP200 算 ACK。但不能藉此證明 JSON 解析/欄位映射/資料庫入庫/後台顯示完成；`30` 未知含義，須斗立回覆。
請斗立查上述 MAC/event_id，確認實際收到內容與保存結果。

此測試走電腦既有網路，**不代表 ESP32 -> 車內 AP -> 後台已完成測試**。
重新啟動檢查：模組仍進入首次配網 AP `ADAS_568AEC`，依程式路徑代表尚未保存上網 Wi-Fi SSID；未看到模組取得 STA IP 或 HTTP 上傳紀錄。需要先完成 2.4GHz Wi-Fi 配網。
工具：`tools/test_backend.py`，預設 dry-run，實際 POST 需 --send。

## ESP32 實板上傳驗證（配網完成後）

由 COM6 讀取執行紀錄，未使用電腦代送，也未重新啟動模組：

```text
I (780405) cloud: site=0 records=1 HTTP=200 result=accepted
I (781635) cloud: site=1 records=1 HTTP=200 result=accepted
I (800455) cloud: site=0 records=1 HTTP=200 result=accepted
I (801505) cloud: site=1 records=1 HTTP=200 result=accepted
```

每次 HTTPS 連線均出現 `esp-x509-crt-bundle: Certificate validated`。
兩個上傳窗口相隔約 20 秒，兩站各有兩批成功，每批一筆。
實板 Wi-Fi -> HTTPS -> 雙後台 HTTP200 的路徑已通過；COM6 讀取結束已釋放。
這些紀錄不顯示 JSON 內容或後台入庫結果，所以仍未證明 CAN 解碼事件、FCW/PDZ 持續時間、去重或後台資料庫保存正確。
請斗立以 MAC `28:84:85:56:8A:EC` 查實板上傳內容。

## EyeCAN 警報台架測試

使用指定 Simulator_EyeCAN 的 EyeCANWrite.exe，500000/channel0/normal，發送 `tools/eyecan_wifi_smoke.txt`。
文字檔 340 個 frame；原工具 Repeat=1 實際觀察有兩次播放，最後正常 `Closing channels... done...`，未強制中止。
包含 700、760、610、620、630；速度40km/h。解析字元格式與 CAN 資料沿用舊測試工具。

上傳紀錄：

```text
I (571931) cloud: site=0 records=3 HTTP=200 result=accepted
I (572961) cloud: site=1 records=3 HTTP=200 result=accepted
I (592301) cloud: site=0 records=4 HTTP=200 result=accepted
I (593141) cloud: site=1 records=4 HTTP=200 result=accepted
```

測試後只讀回 records 分區前128KiB，`tools/eyecan_smoke_journal.bin`。170個有效槽，CRC錯誤0。
使用 `tools/inspect_journal.py` 解碼；以下為同一開機第一輪完整事件，每筆已結束、UTC時間有效、雙站 pending 皆false。

共同 event_id 前綴：`28:84:85:56:8A:EC-EBF34303210BC788-`。

| 事件 | ID最後數字 | CAN來源 | duration/active（秒） | 速度 | 跟車秒數 |
|---|---|---|---|---|---|
| FCW | 30 | 0x700 | 2.723 / 2.723 | 40 | 1.2 |
| HEADWAY_LOW | 31 | 0x700 | 2.723 / 2.723 | 40 | 1.2，門檻1.4 |
| PDZ_FRONT（MOIS） | 32 | 0x630 | 2.732 / 2.732 | 40 | null |
| PDZ_LEFT | 33 | 0x610 | 1.167 / 1.167 | 40 | null |
| PDZ_RIGHT | 35 | 0x620 | 1.169 / 1.169 | 40 | null |

所有樣本 `can_valid_mask=31`，五個目標來源皆新鮮。測得持續時間依 ESP32 實際收件時刻，不以 PC 檔案時間推定；原 EyeCAN 工具每 frame 額外開銷導致時間比標稱長。
HEADWAY_LOW 結束原因為 headway valid 清除（monitor_disabled）；其他第一輪事件為 cleared。
第二輪紀錄跨一次重啟，左側只錄到0.546秒，因此不拿第二輪左側作完整持續時間驗收。後續串口工具已改為開啟前設定 DTR/RTS 為 inactive，避免 pyserial 預設控制線干擾原生USB。

使用者截圖：同一前綴 ID28，code=VEHICLE_STATE，取樣 uptime543847，can_valid_mask=0。
此筆早於第一段 FCW 的 uptime563936 約20.1秒，屬於測試前無新鮮CAN的車況；speed/headway/distance=null 與韌體規則一致。
請斗立查 ID30/31/32/33/35，不能用 ID28 判斷警報接收結果。

這輪證明 CAN -> 本地事件日誌 -> 雙站 HTTP200/ACK 的台架路徑；後台入庫仍需斗立確認。

## 燈號更新

0.1.1 已編譯與主機燈號測試通過，僅更新 app 分區並校驗成功，未清除 NVS 或 records。
實板启动確認 App version=0.1.1、GPIO17/GPIO21 為输出，保留的 Wi-Fi 設定自動連上並取得 `192.168.218.108`。
綠燈亮表示 HTTP 傳送中，HTTP200 後閃兩下，失敗閃三下；GPIO21維持low禁用RS485驅動，GPIO18接收線不強制輸出。
使用者已回覆「有看到綠燈亮／閃」，可見綠燈動作確認；不宣稱以儀器量測亮度或脈衝時序。
更新後上傳紀錄：site0 uptime26065ms / site1 uptime27135ms，各一筆HTTP200，HTTPS憑證驗證通過。

## 0.1.2 次數型警報更新

依使用者確認，FCW / UFCW / 左右LDW / PCW（主機/左右/MOIS）JSON 改 `measurement_type=count,count=1`，移除持續秒數欄位。
合併/分段核心未改，正常接收下同段反覆 frame 算一次，間隔>3秒另立ID。既有 CAN 中斷與重啟結束規則保留。
HEADWAY_LOW / PDZ 的持續時間保留；HMW / DEVICE_FAULT 格式維持。
實際共用 JSON helper 的主機測試：八種次數事件各測 ongoing與final的三個版本，全部count=1且不含duration；六種原持續事件保留duration。事件、日誌、燈號與AP存取回歸测试通過。
ESP-IDF 5.3.1 編譯通過，已在COM6更新app分區並校驗，不清除Wi-Fi或事件。
舊後台已收資料不回改，請斗立依 event_id 去重計次，不把原duration当成次数、不重複累加版本/重送的count。
0.1.2 實板啟動確認版本正確、原Wi-Fi設定自動連上（192.168.218.108），site0 uptime26685ms / site1 uptime28035ms 各一筆HTTP200，HTTPS憑證驗證通過。
此版本次數型JSON內容已用共用序列化helper驗證；未額外重播新警報，後台新的次數欄位仍待斗立以後續警報資料確認。
