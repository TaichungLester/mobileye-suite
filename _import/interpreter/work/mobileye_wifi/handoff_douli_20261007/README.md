# 斗立介接與台架驗收文件

對應韌體0.1.2，2026-10-07。

- 斗立介接說明.docx / 斗立介接說明.md：可寄給斗立的需求、欄位、去重、回應設定及待確認事項。
- 測試清單.md：分階段測試流程與32項驗收案例。
- batch_example.json：次數型、持續型、跟車、無CAN車況與心跳的完整示例。
- uncalibrated_example.json：未校時事件，後台固定用第一次收到時間。
- remote_config_response.json：主站下設定的提案；version須大於設備實際現值。
- config_poll_example.json：同API取得設定的空陣列輪詢提案。

JSON全部是示例，不能直接視為實測數據；不要向正式後台送示例MAC。未代為執行新的硬體測試或POST。Word轉出及驗證狀態見QA_STATUS.md。

既有完整技術規格為上層API_SPEC.md，既有測試證據為上層BACKEND_TEST_2026-10-07.md。發給斗立時建議附本資料夾，並先請確認HTTP200/body 30是否代表資料已保存。
