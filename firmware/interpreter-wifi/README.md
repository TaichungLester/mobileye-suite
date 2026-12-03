# Mobileye Wi-Fi 轉譯器 0.5.4

2026-11-03 交接更新：使用者提供最新 OTA 為 0.5.4、sequence 4，目標 EAL-3587／28:84:85:56:8A:EC；本次未讀取實機成功狀態。下一次序號至少5，並須高於設備實際最高已受理值（失敗也計入）。完整交接見 repo 根目錄 [CLAUDE_HANDOFF_20261103.md](../../docs/interpreter/CLAUDE_HANDOFF_20261103.md)。私有設定、發行 bin 與原始行車資料不提交 Git。

## 0.5.4 行為功能候選版

新增急加速、急減速、急轉彎，不加轉彎未打燈。急轉彎門檻>1.0m/s²；ME6／神盾軸向未確認前鎖定，確認後可由斗立遠端解除。行為設定另存NVS，不改原AP／參數及左右LDW。保留0.5.3 EAL-3587 GYRO診斷。詳細演算法、JSON新代碼與遠端參數見更新說明_0.5.4.txt；目前只是候選版，不表示巴士已更新，部署前須核對OTA授權與接收端。下方0.5.2為原基線說明。

0.5.2改為首次直接嘗試連接本機建置預設的CS-BUS-WIFI，不自動開啟設定AP；連不上也不自行開AP。需換Wi-Fi時，正常啟動後長按BOOT約3秒，再連ADAS_<MAC後六碼>與http://192.168.4.1/。之後通電使用最近保存的AP；已有設定不被預設值覆蓋。密碼只保留在本機私有建置設定，不提交Git。

最新操作見現場WiFi設定_0.5.2.txt及更新說明_0.5.2.txt。0.5.2尚未更新現場巴士；下方0.5.1首次自動開AP說明是舊版行為。CAN／JSON與OTA規則不變。

## 現行版 0.5.1

完整现行規格以斗立_JSON與警報格式_0.5.1.md、JSON_SAMPLE_V2.md、需求整合與JSON_0.5.1.txt為準。舊版段落保留歷史說明，不代表現行JSON要求。

次數型不傳count；持續型不傳ongoing，保留active_duration_sec。心跳新增mobileye_error_code及wifi的ssid/bssid/ip/rssi_dbm，不傳頻率或密碼。0x700 Byte3 bit0=0時取bits7..1錯誤碼，無錯誤0、過期null。每站1024筆PSRAM，斷網不保存、不補傳，HTTP失敗不重送。

當前兩站為CSBus及matificial；Cubi只供韌體下載，不是第三個ADAS站。2026-10-14實機以斗立簽章sequence=2從Cubi下載，已0.5.0→0.5.1成功，state=success；區網管理登入HTTP200，設定版本14、10／60秒上傳與660秒心跳保留，兩站上傳HTTP200。正常OTA已通過，不代表更新斷電／失敗回滾或新欄位後台入庫已通過。

首次未設SSID自動開設定AP，BOOT長按3秒可重開；同區網IPv4管理支援HTTP Basic＋CSRF。網頁OTA可重装同版；簽章遠端OTA僅更高版本且最長24小時有效，本機啟用並SNTP校時才執行。停車維護供電穩定時更新。

0.5.1操作文件：區網管理操作說明_0.5.1.txt、遠端OTA_斗立介接說明_0.5.1.txt、實車測試_0.5.1.md。Cubi下載服務已就緒；接收器驗證仍為舊v2，尚未完整相容0.5.1精簡事件。

## 下方為舊版歷史紀錄

## 0.5.0 區網管理＋預設密碼（已安裝，區網聯測待完成）

同車上區網可用http://adas-<MAC後6碼>.local/或DHCP分配IPv4登入，不必按BOOT；AP救援保留。使用瀏覽器HTTP Basic登入，預設admin／admin123456，管理密碼可改並以salt＋PBKDF2保存NVS；Wi-Fi密碼仍為原值。管理頁和所有寫入API均需認證，寫入再檢查CSRF token，Host／Origin防護與來源限制保留。HTTP不加密，只限可信區網、不對外轉發80埠。

新增espressif/mdns 1.4.0受管理元件；.local若被熱點隔離或不支援，以路由器IPv4列表查詢。功能與操作限制見區網管理操作說明_0.5.0.txt。測試機已於2026-10-14依使用者要求USB寫入目前執行分區0x320000，正常啟動；區網實機驗證尚待完成。不改ADAS格式／遠端OTA授權。

## 0.4.0 簽章遠端OTA（待安裝／聯測）

斗立頂層ota回覆可提供指定MAC、版本、HTTPS網址、大小、SHA256、期限、維護授權及RSA-3072簽章。只接收已設定matificial收件端；CSBUS無此權限。本機AP設定頁需先啟用遠端更新（預設關閉），本次開機SNTP已同步才接受指令；版本須更新、NVS序號遞增，失敗不自動重試。簽章私鑰在專案外保護保存，僅公鑰進韌體。保留手動網頁OTA與rollback。

斗立上傳另有ota_status回報；既有ADAS取樣／事件格式不變。遠端下載來源限定matificial及既有Cubi精確主機。程式已準備，尚未燒錄、不自動上架檔案或啟用遠端權限；現有0.3.0可用網頁OTA安裝本版。介接與安全限制見遠端OTA_斗立介接說明_0.4.0.txt，管理者簽章操作見遠端OTA_離線簽章操作.txt。

## 0.3.0 設定網頁OTA

設定AP的http://192.168.4.1新增.bin上傳、版本／大小提示與進度。POST /api/firmware需要AP介面及設定token，串流寫入非執行中的OTA分區、完整驗證後才切換啟動分區，2秒後重啟。只接受ESP32-S3 mobileye_wifi、帶SHA256、版本0.3.0起的應用映像；不是韌體簽章驗證，不允許任意來源。保留原JSON／CAN及NVS設定，移除已無作用的跟車門檻設定欄。

啟用bootloader rollback，首次OTA啟動約30秒後自檢確認；不以外網或CAN有無資料作為確認条件。首次部署需要USB一起更新bootloader和應用程式；不能只寫app。操作、風險與實機尚待驗證項目見OTA操作說明.txt。測試機28:84:85:56:8A:EC已於2026-10-13完成USB安裝0.3.0，正常啟動且兩站HTTP200；實機網頁OTA與回復仍待測試。

## 0.2.4 停用 HEADWAY_LOW

不再產生或上傳自訂門檻的HEADWAY_LOW事件；保留Mobileye原生HMW及取樣headway_sec、estimated_distance_m、front_vehicle_detected。舊門檻設定保留相容但不再觸發事件。下方HEADWAY_LOW規則均為歷史說明。

## 0.2.3 持續時間欄位精簡

持續型事件只上傳active_duration_sec，不再上傳duration_sec。內部總跨度計算與事件合併規則不變。後台同一段事件覆蓋更新，不累加秒數。完整現行格式見JSON_SAMPLE_V2.md；下方舊版本欄位為歷史說明。

## 0.2.2 前車取樣旗標

sample新增front_vehicle_detected（true／false／null），來自0x700 Byte 2 bit 0，獨立於跟車數值。0x700缺失或過期傳null；前車存在但無有效跟車數值時傳true且跟車秒數／估算距離為null。不新增警報事件，跟車過近規則不變。0.2.1起次數型僅傳code/start_time_ms/count，持續型移除last_seen_time_ms/end_time_ms/end_reason並保留ongoing。

## 0.2.0 事件與車況取樣 精簡格式

資料改為adas.v2：外層sample_time_ms及sample為各站取樣當下車況；data為期間內不同事件，包含已解除短警報，同事件仍内部只留最新版本。無事件也發車況，事件時間不覆蓋取樣時間。去掉車號、長ID／version、送出時間與除錯計數。設定詢問仍用adas.v1以保留相容。
完整格式及未校時無法可靠去重的限制見JSON_SAMPLE_V2.md。接收端需更新，Cubi0.2.0支持v1／v2；此版修改尚需燒錄與後台聯測才算上線，不把HTTP200等同格式已正確入庫。

## 0.1.8 實際兩站回覆格式 優先於歷史協議

各站可用頂層sample_rate（秒）更新自己的上傳間隔，範圍5..3600整數。僅HTTPS matificial.com／www.matificial.com這個已設定收件端可用car_no改車號、diagno_rate改心跳（30..3600秒整数）。主副站位置不影響這個車號／心跳權限。
缺欄位、null、空字串車號、非數字秒數、超範圍或控制字元車號等逐欄略過，保留最近有效設定；有效欄位仍可套用。相同值不增加version或寫NVS；有變更才version+1并原子保存，保存失敗保留原值。頂層格式無需後台提供version。
連線後兩站各主動詢問一次config_poll，無警報時也按設定輪詢週期（預設300秒）詢問兩站；每次失敗不重試，等下次新輪詢。舊主站config/version回覆保留相容，但非matificial来源的vehicle_no與heartbeat_interval_sec同樣略過；與頂層字段同包時優先頂層格式。空白car_no不再作清除命令；如需清除仍用本地設定。
BOOT按下／放開增加串口日誌，任何一次運行中長按3秒可重新開啟設定AP，不限只開一次。沒有變更RESET行为或開放車內LAN設定接口。

## 0.1.7 雙站獨立頻率 優先於歷史說明

主站與副站各自設定primary_upload_interval_sec／secondary_upload_interval_sec（5..3600秒整數）。兩項仍只由主站回覆config套用，副站回覆忽略；配網頁亦能分別設定供本地測試。
舊NVS設定遷移後兩站沿用原共用間隔，保留Wi-Fi、URL、車號與設定版本，不自動套用20／60示例。新參數沒帶的站維持原值。舊upload_interval_sec為相容別名，一次更新兩站；禁止同包混用舊欄位與新欄位，以免覆蓋。
每站獨立PSRAM暫存1024筆不同ID，同ID取最新版本；兩站共2048筆，約288KiB，發送快照另約144KiB。快站消耗／失敗不清掉慢站。期間不同警報皆保留至該站窗口，在容量上限內成立，满容量新ID可能丟棄，不能保證任意事件量零遺失。dropped_*為兩站RAM丟棄記錄合計，同事件可能按站計兩次，不是獨立警報次數。
每批最多16筆，窗口內可拆多批；間隔是上傳窗口，不是保證每個間隔只有一次HTTP。HTTPS順序發送／每次最多8秒超時，兩站實際送達時間可能延後，不承諾精準週期。
持續事件以較短站間隔更新快照供兩站暫存；慢站保留最新版本。心跳仍共用取樣週期，依各站窗口送出。批次外層另帶primary_upload_interval_sec與secondary_upload_interval_sec便於確認當時設定；舊心跳upload_interval_sec代表主站間隔。
0.1.6的斷網不保存、不補傳、每站失敗不重送維持。設定新車號只作用新事件。禁止降回舊設定reader，以免丟失擴充設定。

## 0.1.6 即時單次傳送 優先於下方歷史說明

2026-10-13需求變更：不做離線保存、補傳、失敗重送。原先72小時Flash保存及雙站待確認機制停用，舊Flash事件不讀取、不上傳，也不刪除。NVS設定、車號、RTC校時仍保留。
- Wi-Fi連線且啟用上傳時，窗口內新事件暫存RAM，最多64筆不同ID，同ID只保留最新版本。每批最多16筆，兩站各嘗試一次；即使主站HTTP失敗，只要Wi-Fi仍連線，副站仍嘗試。任何失敗皆不重新排隊。
- Wi-Fi斷線／停用上傳：丟棄RAM暫存。恢復後重新開始事件追蹤，不延續離線段；短暫斷線也用連線代次識別。Wi-Fi有連但Internet/API故障時，正常嘗試一次後丟棄。
- 斷電RAM資料遺失，不保存事件。舊records分區仍保留，這版不使用；不可因回退舊韌體意外恢復舊日誌補傳。
- 主站config仍可透過成功HTTP200回應取得；設定詢問每個既定週期僅嘗試一次，失敗等下次新詢問，不重送同批事件。
- dropped_*為本次開機RAM丟棄計數，不再是Flash淘汰累計；暫存已取出後的HTTP失敗只在傳送log記錄，無法據這些欄位統計各站所有遺失量。persistence_errors保持0（沒有事件保存）。
- event_id/version仍用於事件更新與後台去重；後續新的累計版本不是失敗重送。若結束版本遺失，後台可能只見ongoing，應視為結束狀態未知，不能自行補算時間或誤認一直持續。
只完成開發端測試／編譯不代表已燒入模組；需另行確認裝置版本及台架斷網／HTTP失敗聯測。

## 0.1.5 車號設定

新增vehicle_no，空字串表示未設定，最多32 UTF-8 bytes，不含控制字元。可在配網頁獨立保存，或由主站回傳config設定（version須大於裝置目前版本）。未帶欄位保留原值，空字串清除。MAC仍是装置識別。
車號在每筆data內，按事件建立時保存；持續中／離線歷史不套用後來更改的車號。心跳採取樣時設定。舊設定與104-byte事件自動相容載入，舊事件車號為空。不清除日誌或NVS。
事件Flash新格式magic=0xAD450102，每槽仍256 bytes，事件結構144 bytes；舊格式0xAD450101仍可讀。寫入新版後不可直接降回0.1.4舊reader，否則新記錄會被舊版視為不相容；回退需先規劃資料遷移。
主站回傳範例：{"config":{"version":10,"vehicle_no":"ABC-1234"}}；version=10僅示例。副站回覆不能改設定。

## 0.1.4 簡化版（優先於下方舊版說明）

- 不再產生 VEHICLE_STATE；設定頁移除一般狀態週期。state_interval_sec 僅保留設定相容性，不再生效。
- 保留所有警報與事件當下車速／跟車資訊；保留 DEVICE_STATUS 心跳（預設300秒）。
- Cubi 接收器0.1.2隱藏歷史 VEHICLE_STATE；警報不顯示 CAN ID 有效清單與診斷詳情。
- 心跳只顯示「有收到車輛 CAN／未收到車輛 CAN」，由 can_valid_mask 是否非零判斷：最近1.5秒有收到任一指定ID，不代表車上所有CAN資料都有效。
- 原始 JSON 診斷欄位保留。離線舊車況可能尚有待送記錄，為保留資料不清除 Flash；後台可忽略。
- 只更新程式分區；保留配網、後台URL、設定與日誌，不改兩站數量。

專案：`D:\esp\mobileye_wifi`。獨立於原 SPP 專案 `D:\esp\mobileye_interpreter`，未修改原韌體。
目標板：Waveshare ESP32-S3-RS485-CAN，16MB Flash / 8MB PSRAM；不是 ESP32-WROOM-32。

## 已實作

- CAN 500 kbit/s、Standard 11-bit、DLC 8，接收 0x700 / 0x760 / 0x610 / 0x620 / 0x630。
- MOIS 預設 0x630，依使用者確認使用 Shield 相同 payload。左右鏡頭為 0x610 / 0x620。
- 原始 CAN 持續讀取，事件持續時間不是每 20 秒才取樣。
- Wi-Fi 配網 AP `ADAS_<STA MAC 後六碼>`，連上車內 AP 後以 HTTPS POST JSON 到雙後台。
- 預設 20 秒上傳窗口、20 秒車況記錄、300 秒心跳、300 秒設定輪詢。
- 雙站獨立 ACK、重送、72 小時保留上限、8MiB Flash 日誌。
- 初次配網網頁、連線測試成功才保存、NVS 設定、NTP / 板載 RTC 校時。
- 僅主站可回傳遠端設定；協議草案見 [API_SPEC.md](API_SPEC.md)。

## 硬體

| 功能 | 此板連線 |
|---|---|
| 板載 CAN TX / RX | GPIO15 / GPIO16，已內接收發器，不要沿用舊模組 GPIO4 / GPIO5 |
| Mobileye / 模擬器 | CANH -> 板 CANH、CANL -> 板 CANL；依系統接參考地 |
| RTC PCF85063 | SDA GPIO39、SCL GPIO38，I2C 0x51 |
| BOOT | GPIO0；運行中長按三秒打開設定 AP |
| 供電 | 依該板原廠規格；USB 燒錄測試時避免外部電源回灌 |

韌體採 TWAI NORMAL 模式，會對有效 CAN frame ACK，但不主動發 CAN 資料。
終端電阻須依總線端點配置；不要在車上既有終端之外盲目加電阻。
本次 EyeCAN + Waveshare 台架配置：使用者確認模組 CAN 終端 jumper 應設為 **120Ω**。此為 jumper 設定，不代表整組 CANH/CANL 實測電阻；「0」也不能解讀成短接 CANH/CANL。2026-10-07 重試已確認 CAN 警報接收與雙站上傳，詳見 `BACKEND_TEST_2026-10-07.md`。實車是否啟用此 120Ω，仍須依現有總線終端配置判斷，不直接沿用台架設定。
ESP32-S3 僅支援 2.4GHz Wi-Fi，此專案不使用 SPP/BLE/RS485。

## 燒錄與第一次設定

在 ESP-IDF 5.3 PowerShell：

```powershell
cd D:\esp\mobileye_wifi
idf.py build
idf.py -p COM9 flash monitor
```

COM9 只是範例，請確認新板實際 COM 埠。本專案已設定 esp32s3，不要燒到 WROOM-32。
不要直接執行 erase-flash：會刪除配網、設定及離線事件。

1. 用手機/電腦連 `ADAS_XXXXXX`，初版設定 AP 密碼 `adas123456`。
2. 開啟 `http://192.168.4.1`，掃描/選擇車內 2.4GHz AP，輸入密碼。
3. 等待最多約 40 秒連線测试；成功才保存。失敗保留舊設定。
4. 網頁可設定上傳/車況/心跳間隔、跟車門檻及暫停上傳。
5. 配網後重開機只開 STA；需要重新設定時，運行中長按 BOOT 三秒。
6. 0.1.3起頁面下方新增「後台網址」，可修改primary_url與secondary_url後按「保存後台網址」。兩站均須為完整HTTPS網址，最多191 bytes；Cubi包含/ingest/密鑰，不分享完整網址截圖。
7. 網址保存按鈕只修改兩站網址，不改Wi-Fi或傳送週期，也不試送。仍待送的資料會依原站點ACK狀態送往新址；原站點已確認的舊資料不自動補給新站。改網址屬本地設定，後台遠端不可修改。

初版 AP 開啟後保持到下次重開機。設定接口只允許從裝置 AP 介面存取；寫入須帶當次 token。
正式交付前應改為每機唯一 AP 密碼，不能把目前共用測試密碼視為正式安全設計。

## 事件規則

- 0.1.2 起 FCW、UFCW、PCW（含主機/左/右/MOIS）、LDW_LEFT/RIGHT 為次數型，每個獨立 event_id 輸出 `measurement_type=count` / `count=1`，不再輸出 duration_sec / active_duration_sec。每個方向分別計數。
- 同一 event_id 的 ongoing / 結束 / 重送 / 版本更新不是新增次數；後台以獨立事件ID計數，不能直接累加所有收到的 count。
- HEADWAY_LOW、PDZ_LEFT/RIGHT/FRONT 保留持續時間；HMW / DEVICE_FAULT 尚未指定改次數，維持原持續時間格式。
- 一般事件最後一次警報到下一次警報間隔 <= 3000ms 合併；超過才新建事件。
- PDZ 左/右/MOIS 分別計算，間隔 <= 500ms 合併，超過就分開。
- 同一事件反覆發生更新同一 `event_id` / 遞增 `version`；結束後保留最終版本。不同事件不互相覆蓋。
- 持續型 `duration_sec` = 最後警報時間 - 首次警報時間，包含容許的短暫間隔。
- 持續型 `active_duration_sec` = 相鄰收到的有效持續警報之間隔累加，排除短暫解除段。它是 CAN 取樣估計，不是攝影機内部精確時間。
- 20 秒内開始又結束的事件仍保留；持續事件每上傳窗口保存最新版本。
- CAN 來源超過 1500ms 無資料，仍未結束的事件以 `data_lost` 結束，不延長其持續時間。PDZ 可能先達到 500ms 合併逾時而結束。
- 重新上電不合併跨開機事件，已保存的 ongoing 記錄以 `reboot` 結束。
- 跟車過近 `HEADWAY_LOW`：Mobileye `headway_valid` 有效，且跟車秒數 < 門檻。預設 1.4 秒，可調 0.1 秒精度；不另設最低車速。
- 同一段跟車過近的門檻固定，設定修改從下一段生效。Mobileye headway 失效則結束該段。
- 未校時事件始終 `time_valid=false` / 時間 null，後台用接收時間；持续時間仍來自單調時鐘。後台收到多次版本須保存第一次接收時間，不能每次重送重設開始時間。

## 三天保存的實際限制

8MiB / 每物理槽 256 bytes = **32768 槽**。新版本需追加寫入，舊版才淘汰，因此不是保證可存 32768 段事件。
保留策略為最長 72 小時；容量滿時按扇區淘汰：已確認/過期資料優先，再心跳、車況、已結束事件。
當前持續事件保護不淘汰；淘汰以 16 槽扇區為單位，可能一併淘汰該扇區的其他資料。
任一後台未確認的被淘汰資料計入 dropped 計數，心跳回報。

預設三天約有 12960 筆車況 + 864 筆心跳，剩餘容量供警報歷史與更新周轉。
必須以實車事件率驗證能否完整保留三天；高事件率或高頻遠端設定可能提早滿容量。
未校時且無有效 RTC 時無法得知斷電多久，72 小時清除會依已累計運行時間估計；NTP/RTC 有效後使用實際時間。
短警報在結束時排隊落盤；持續事件每窗口落盤。突然斷電可能遺失還在 RAM/寫入佇列中的最新資料，最長窗口約 20 秒，不是零遺失設計。

## 驗證狀態

- ESP-IDF 5.3.1 / ESP32-S3 編譯通過。
- 主機 C 事件測試通過：MOIS、左右獨立、500/501ms、3000/3001ms、門檻變更、CAN 中斷、未校時、速度有效性。
- 主機 NOR Flash 模擬測試通過：雙站 ACK、舊 ACK 不影響新版本、兩個斷電寫入階段復原、重啟結束事件、滿容量優先級、72 小時到期、CRC 損壞。
- 設定測試通過：版本判斷、範圍/精度、遠端禁止項目、保存失敗保留舊值、配網保存及不回傳密碼。
- 設定頁 AP 存取修正：HTTP server 為 IPv6 dual-stack，IPv4 連線會以 mapped IPv6 回報；原 IPv4-only 判斷導致錯誤 403。已支援兩種格式，保留拒絕車內 LAN 存取的限制；IPv4 / mapped IPv6 / 非 AP 拒絕測試通過。
- 2026-10-07 已燒錄 Waveshare 實板：COM6、MAC `28:84:85:56:8A:EC`，Flash 16MB / PSRAM 8MB。韌體校驗、PSRAM 自測、32768 槽日誌初始化、AP `ADAS_568AEC`、DHCP 與 CAN 驅動啟動通過。
- 配網完成後，已確認實板 HTTPS 憑證驗證通過；兩個正式後台各連續兩批 HTTP200，相隔約20秒。詳見 `BACKEND_TEST_2026-10-07.md`。
- EyeCAN 台架：已從 Flash 日誌 CRC 驗證 FCW、HEADWAY_LOW、左/右/MOIS PDZ 的來源、持續時間、40km/h 與雙站 ACK。詳見 `BACKEND_TEST_2026-10-07.md`。
- **後台入庫/顯示/去重、精確間隔邊界的實板測試及完整實車流程仍待驗證。** HTTP200 不代表這些項目已完成驗收。

## 原 RS485 綠燈改作 Wi-Fi 上傳燈（0.1.1）

- HTTP 傳送期間綠燈亮；HTTP200 後短閃兩次；失敗短閃三次，等待期間熄滅。
- 每個後台各自有一組燈號，設定輪詢也是一次 HTTP 傳送。
- GPIO17（TXD1）控制 LED2 綠燈，低電位亮；GPIO21 固定低，禁止 RS485 驅動器發送。
- GPIO18（RXD1）由隔離晶片輸出，不作為 LED 輸出控制；藍燈保留硬體接收用途。此版本不支援 RS485 通信。
- 綠燈的成功定義仍是 HTTP200，不等於資料已入庫。
- 已實板燒錄0.1.1，重新自動連Wi-Fi並雙站HTTP200；使用者確認看得到綠燈亮／閃。
- 依 [Waveshare 原廠原理圖](https://files.waveshare.com/wiki/ESP32-S3-RS485-CAN/ESP32-S3-RS485-CAN-Schematic.pdf) LED2/R21/R26/U9/U7 確認，不需外加 LED 或改線。

尚未實作 OTA 下載（分區只預留）、加密 Flash/NVS、安全開機、每機獨立配網密碼、遠端變更後台 URL/車內 Wi-Fi。
HTTPS 不繞過憑證驗證；若首次 NTP 不通且 RTC 未校時，可能暫時無法完成 HTTPS，事件仍保存。

## 主機測試

在 Visual Studio x64 Native Tools Command Prompt：

```bat
cd /d D:\esp\mobileye_wifi\tests
cl /nologo /std:c11 /W4 test_engine.c ..\main\event_engine.c /Fe:test_engine.exe
test_engine.exe
cl /nologo /std:c11 /W4 /I stubs test_store.c /Fe:test_store.exe
test_store.exe
cl /nologo /std:c11 /W3 /I stubs /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_config.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_config.exe
test_config.exe
cl /nologo /std:c11 /W4 test_ap_access.c /Fe:test_ap_access.exe
test_ap_access.exe
cl /nologo /std:c11 /W4 /I stubs test_led.c /Fe:test_led.exe
test_led.exe
cl /nologo /std:c11 /W4 /I C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON test_metrics.c C:\Espressif\frameworks\esp-idf-v5.3.1\components\json\cJSON\cJSON.c /Fe:test_metrics.exe
test_metrics.exe
```

後續上板先將後台換成測試 HTTPS 服務，模擬 200 / 500 / 斷網 / 單站失敗，確認相同事件雙站資料及去重正確，再接正式網址。
