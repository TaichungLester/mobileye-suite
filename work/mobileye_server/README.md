# 辦公室 WSL ADAS 接收測試 server

## 0.5.1 韌體配套

接收器為0.2.1-ota-host，新增--firmware-dir公開指定.bin下載，管理頁仍只留本機。Cubi下載與斗立簽章遠端OTA已於2026-10-14實機通過；詳見CUBI_OTA下載設定.txt。接收器JSON驗證仍採舊v2，尚未完整相容0.5.1精簡事件，不能宣稱新版警報入庫可用。下方接收器規則為舊版。

## 最新版本0.2.0 事件與車況取樣

支持adas.v2的sample_time_ms／sample／精簡data，同時保留舊adas.v1接收。取樣另存samples表，mac+取樣時間去重；警報用mac+code+事件開始時間識別，较新的取樣覆蓋舊快照。未校時沒有ID無法可靠去重，分別保留避免誤合併。
畫面增加當下取樣車速／跟車／估算距離／故障碼表，事件時間與取樣時間分列，取樣車速不是事件開始時車速。原資料庫與密鑰保留。
更新包mobileye_server_wsl_v020.zip，替換server.py、test_server.py、test_compact.py等程式，保留data；測試命令python3 -m unittest -v test_server.py test_compact.py。新版格式請同步斗立接收端後再燒錄。

## 最新版本0.1.7 雙站頻率設定

支持主站回傳primary_upload_interval_sec及secondary_upload_interval_sec（各5..3600秒整数）。舊upload_interval_sec可設定兩站但不可與新欄位混用；模板已改為新欄位，version=13只是示例。搭配韌體0.1.7，兩項都只從主站採用。
更新包mobileye_server_wsl_v017.zip，16項測試。更新後修改模板版本高於裝置與本機保存版本，再用set命令保存；具體步驟仍見CUBI_CONFIG_TEST.md。

## 最新版本0.1.6 Cubi主站設定測試

支援從本機CLI指定每台MAC的遠端設定，保存SQLite；上傳／config_poll成功回應僅在目標version大於裝置版本時帶config。支持version、upload_interval_sec、heartbeat_interval_sec、headway_threshold_sec、vehicle_no，其他鍵拒絕。不新增公開管理API、不變更密鑰。
操作見CUBI_CONFIG_TEST.md，包為mobileye_server_wsl_v016.zip，15項測試；以下0.1.5等說明為歷史更新。不使用Cubi主站測試時，無已存遠端設定的裝置仍只回一般成功回應。

## 最新版本0.1.5（以下0.1.1為歷史說明）

一般頁移除警報計次與跟車統計區塊，保留事件明細及2秒跟車分類。新增車號欄，使用每筆data的vehicle_no；舊記錄未提供／空字串顯示 —，不以目前車號回填舊事件。不修改SQLite格式或接收密鑰。
更新包mobileye_server_wsl_v015.zip，13項測試。保留data，依下方步驟替換程式並重啟即可。

HEADWAY_LOW 全部保留；active_duration_sec 不足2秒的已結束事件標為「短暫跟車過近」，不計入跟車過近統計；已結束且達2秒才按MAC+event_id計一次。持續中的事件待結束再統計。畫面此事件的時間顯示有效累計，原duration_sec（含合併間隔的跨度）仍在原始JSON。缺少有效時間不推估、不納入。歷史記錄也依同樣規則分類。
2秒是測試篩選門檻，不能識別插車，不能判定駕駛責任或違規。僅Cubi後台實作；斗立要採用需同步此規則。不修改韌體、原始資料或密鑰。

畫面「跟車秒數」改為「最小跟車秒數」，讀取每段事件的 min_headway_sec；未提供時顯示 —，不以最後一次值代替。這是該事件警報成立時有效取樣的最小值，並非完整行車歷史的最小值。心跳仍不顯示跟車資訊。不修改韌體或原始JSON。

搭配Wi-Fi韌體0.1.4：車況快照不再產生，一般畫面隱藏歷史車況；警報不顯示CAN有效清單與主機診斷。設備心跳僅顯示最近1.5秒有無收到任一指定車輛CAN。null仍顯示 —。JSON及資料庫不變，詳細原始欄位仍可除錯。
依下方更新步驟替換程式並重啟，保留data。新版更新包為mobileye_server_wsl_v014.zip；不需要重設Funnel或接收密鑰。新版測試共12項。

接收程式0.1.1，對應轉譯器adas.v1／韌體0.1.2以上。Python3.10以上，只使用標準函式庫，不需pip或sudo。這是少量設備的測試接收器，非正式營運服務；Python內建HTTP伺服器不作正式公開網站部署。

## 0.1.1 查看頁更新

- VEHICLE_STATE 顯示「車況快照」：預設20秒取樣最新有效資料，不是平均值。
- DEVICE_STATUS 顯示「轉譯器心跳／運作狀態」：預設300秒，另外顯示韌體、設定版本、取樣時運行毫秒、累計淘汰與保存錯誤、傳送週期。
- 空值顯示 —，不是零；CAN 有效性依 can_valid_mask，主機狀態依 fault_bits。部分有效須依實際鏡頭配置判斷，不直接當作故障。
- 心跳可離線補傳，僅表示該筆取樣時有運行；不判定目前在線。設備最後收件時間也可能來自舊資料補傳。
- 更新不修改 JSON、資料庫、設備設定或接收密鑰。

### 更新既有辦公室 server

傳送新版包至 Downloads/mobileye_server 並解壓。在原 server 視窗按 Ctrl+C，於 WSL 執行：

```bash
cd ~/mobileye-server
cp server.py server.py.v010.bak
cp /mnt/c/Users/lestercubi/Downloads/mobileye_server/{server.py,test_server.py,README.md} ./
python3 -m unittest -v test_server.py
python3 server.py
```

只替換程式，保留 data 整個資料夾；不要重新建立密鑰或刪除資料庫。Tailscale Funnel 不需重設。

## 架構與界線

車內轉譯器 → 車內AP上網 → Windows Tailscale Funnel公開HTTPS → WSL本機18080 → SQLite。

- 18080為接收端，只開/health及帶密鑰的POST路徑；不顯示資料。
- 18081為本機查看頁；**絕不可用Funnel公開18081**。
- 兩個服務皆僅綁127.0.0.1。Windows通常能透過localhost访问WSL服務，但實際需先測通，不能跳過。
- 隨機64字元密鑰放在URL路徑以相容現有韌體；不要把完整接收URL貼在聊天、截圖、公開log或Git。這是共享秘密，不是硬體身分驗證，也沒有防重放。正式版應改獨立設備憑證/標頭驗證、反向代理、限流與監控。
- 預設只接受MAC28:84:85:56:8A:EC；新增設備在data/config.json的allowed_macs加入MAC後重啟。
- 原始批次完整保留於receipts；event按MAC+ID去重，只更新大version，首次收件時間固定。保存交易提交成功才回200；不回遠端config、不改設備設定。
- 原始資料含重送與舊version，計次頁以events的獨立ID統計，含未結束段。
- 無GPS欄位，因此沒有位置或地圖功能。

## 一 將部署包放到辦公室電腦

用AnyDesk的檔案傳輸，傳送mobileye_server_wsl.zip至辦公室Windows使用者Downloads，解壓縮成資料夾：

`C:\Users\lestercubi\Downloads\mobileye_server`

server.py、test_server.py及README.md應直接位於這個資料夾，不再多包一層。

在辦公室PowerShell手動執行下列指令。命令只操作新建的mobileye-server資料夾；如已有同名專案，先換新路徑，避免覆蓋。

```powershell
wsl -d Ubuntu-22.04 -- bash -lc 'mkdir -p ~/mobileye-server && cp /mnt/c/Users/lestercubi/Downloads/mobileye_server/server.py /mnt/c/Users/lestercubi/Downloads/mobileye_server/test_server.py /mnt/c/Users/lestercubi/Downloads/mobileye_server/README.md ~/mobileye-server/'
wsl -d Ubuntu-22.04 -- bash -lc 'cd ~/mobileye-server && python3 -m unittest -v test_server.py'
wsl -d Ubuntu-22.04 -- bash -lc 'cd ~/mobileye-server && python3 server.py --init'
```

--init只在沒有設定檔時產生新密鑰，再執行不會覆蓋現有密鑰。不傳送到雲端。

## 二 啟動與本機驗證

```powershell
wsl -d Ubuntu-22.04 -- bash -lc 'cd ~/mobileye-server && python3 server.py'
```

先保持此視窗開啟。出現Ingest localhost:18080與dashboard網址後，在辦公室Windows瀏覽器開：

- http://127.0.0.1:18080/health 應顯示ok=true。
- http://127.0.0.1:18081 顯示查看頁，尚無實際資料是正常的。

另一個PowerShell也可唯讀檢查：

```powershell
Invoke-RestMethod http://127.0.0.1:18080/health
```

若連不到，先檢查WSL服務是否仍在執行、埠是否被占用及localhost轉送，**不要為了省事改綁0.0.0.0或關防火牆**。兩個埠均可用命令列參數改號，Funnel目標要同步改。

## 三 Windows 安裝並登入 Tailscale

在Windows安裝官方Tailscale並手動登入：https://tailscale.com/download/windows

帳號登入、管理員/UAC授權与Funnel公開存取核准由使用者操作；不提供密碼給助手。安裝後新開PowerShell：

```powershell
& 'C:\Program Files\Tailscale\tailscale.exe' status
```

## 四 開啟外網接收

**下列指令會把18080接收端公開到網際網路，請確認辦公室允許此用途才執行。**不公開18081查看頁，不需要開路由器入站埠或公開SSH。

```powershell
& 'C:\Program Files\Tailscale\tailscale.exe' funnel --bg 18080
```

第一次可能要求開瀏覽器核准MagicDNS、HTTPS及Funnel。取得https://某電腦.某名稱.ts.net。Funnel仍是Beta且有頻寬限制，適合本次台架/實車測試，不提供正式服務可靠性保證。

用手機關WiFi改行動網路，開https://該網址/health。可分享不含密鑰的health結果給助手；不要分享完整接收密鑰。若DNS剛建立可能需要等待；憑證錯誤不要繞過驗證。

## 五 設定轉譯器

在辦公室PowerShell執行，**輸出為秘密，只在你自己的畫面複製**：

```powershell
wsl -d Ubuntu-22.04 -- bash -lc 'cd ~/mobileye-server && python3 server.py --show-ingest-path'
```

將公開HTTPS主機名稱加上輸出的/ingest/密鑰，就是完整接收URL。透過轉譯器BOOT長按3秒的本地配網頁更改其中一個後台網址，另一個保留原址。本程式不代為修改轉譯器。

若要保留斗立主站遠端設定能力，優先只替換副站；若主站改成本server，此版不回config，仍可收資料但不下遠端設定。

先確認URL長度在設備設定上限內，WiFi仍可上網；不得關閉HTTPS憑證驗證。再正常上傳或播放EyeCAN。查看頁看到真實MAC、最後收件及原始JSON，即可確認保存，不只看設備200或燈號。

## 六 保存與停機

資料在WSL的~/mobileye-server/data：config.json為秘密；adas.sqlite3與WAL/SHM含測試資料。不要上傳或分享這個data資料夾。

目前無自動過期清除，資料庫會成長；定期監測磁碟與備份。備份應使用SQLite backup API或停server後复制，不能在執行中只复制主DB而漏WAL。初版沒做自動重啟；Windows/WSL重啟後需手動重新啟動server。Windows須保持開機不休眠，現有其他WSL程式不需停止。

停止server：在執行server的視窗按Ctrl+C。

停止公開外網接收：

```powershell
& 'C:\Program Files\Tailscale\tailscale.exe' funnel --https=443 off
```

這只關閉該443Funnel；執行前確認沒有共用別的服務。勿用funnel reset，以免移除其他既有設定。

## 後續可增加

Windows登入後自動啟動WSL接收服務、Tailscale無人值守、資料匯出及備份、磁碟容量告警、設備別認證、遠端config與管理頁身分驗證。這些初版未實作。

## 官方參考

- https://learn.microsoft.com/en-us/windows/wsl/networking
- https://tailscale.com/docs/reference/tailscale-cli/funnel
- https://tailscale.com/docs/features/tailscale-funnel

本機測試只在開發電腦執行；辦公室WSL與外網Funnel須按上述步骤另行驗證。
# 0.5.1 韌體配套說明

此接收器版本為0.2.1-ota-host（獨立於模組韌體版號），新增--firmware-dir及公開/firmware/mobileye_wifi_<版本>.bin下載。只公開18080，18081管理頁不公開。詳見CUBI_OTA下載設定.txt。

2026-10-14已驗證Cubi外網下載0.5.1完整檔案，斗立回覆簽章後模組成功更新。Cubi不是第三個ADAS站，也沒有OTA指令觸發權。

重要：接收器事件驗證仍採舊v2，尚未完整相容0.5.1移除count/ongoing/duration_sec的新事件；本次修改只提供下載，不宣稱新版事件入庫可用。
