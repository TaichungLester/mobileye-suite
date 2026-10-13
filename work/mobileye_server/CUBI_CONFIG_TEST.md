# Cubi 主站回傳設定測試

使用接收器0.1.7；雙站獨立頻率需模組韌體0.1.7。只在辦公室本機命令列改設定，不開公開設定API。

1. 傳送mobileye_server_wsl_v017.zip至辦公室Downloads並解壓成mobileye_server，停止原server。
2. WSL執行下列命令，只替換程式及範例，不刪data、不重設密鑰：

```bash
cd ~/mobileye-server
cp server.py server.py.before_v016.bak
cp /mnt/c/Users/lestercubi/Downloads/mobileye_server/{server.py,test_server.py,README.md,remote_config_example.json,CUBI_CONFIG_TEST.md} ./
python3 -m unittest -v test_server.py
```

應為16項測試OK。在文字編輯器修改remote_config_example.json：兩站間隔與vehicle_no填測試值；version必須大於模組上傳的config_version，以及Cubi先前存的遠端版本。13只是範例。每次更改都提高version；不要無條件每次回覆加1。

3. 保存測試設定並啟動：

```bash
python3 server.py --set-remote-config remote_config_example.json --mac 28:84:85:56:8A:EC
python3 server.py
```

設定保存在SQLite，後續更新可在另一個WSL視窗重跑set命令（不需停服務），新version必須更高。若重新載入同version會拒絕，以免同版內容不一致。

4. 模組運行中長按BOOT約3秒，連設定熱點，開http://192.168.4.1。主站填你現有的完整Cubi HTTPS接收網址，包含/ingest/密鑰。副站建議改成斗立matificial網址，仍維持兩站，不要兩欄都填Cubi。保存後台網址，密鑰不需分享。
5. 改主站網址會提高模組config_version；若達到／超過範例version，請提高範例version並重跑set命令。不要為此重新產生密鑰。
6. 等模組下次上傳／設定詢問：回應含ok、receipt_id、received及config。模組只接受主站設定，副站設定忽略。
7. 查看http://localhost:18081/latest.json：批次config_version應更新，新事件的vehicle_no應為設定車號。持續中／舊事件仍保留舊車號，所以不是每筆都立即改。若無新警報，等心跳（預設300秒）也可驗證車號。

裝置上傳版本已等於／大於目標時，Cubi不再帶config，只回一般成功回應。收到版本提升只證明裝置版本更新，仍須核對新記錄車號等值，確認實際套用。
離線時無法即時取得設定；沒有警報也不保證20秒一批，閒置設定詢問預設300秒。18081仍不可公開。
待斗立支援後，把主站切回斗立、副站Cubi，再確認網址保存後的版本；Cubi回傳設定將被裝置當作副站回覆忽略。
