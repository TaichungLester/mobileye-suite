# Bluetooth Terminal Receiver

一個類似 Bluetooth Terminal HC-05 的 Android App，**只接收資料、不傳送資料**。用來驗證/監看任何走 Bluetooth Classic SPP 的模組（HC-05、HC-06 或其他 UART-Bluetooth 橋接晶片）持續送出的文字資料。

## 技術規格

| 項目 | 內容 |
|---|---|
| 語言 | Kotlin |
| 架構 | MVVM（Repository + ViewModel + StateFlow） |
| 藍牙 | Bluetooth Classic SPP（RFCOMM），**不使用 BLE** |
| SPP UUID | `00001101-0000-1000-8000-00805F9B34FB` |
| 最低支援 | Android 8.0（API 26） |
| 目標/編譯 | Android 15（API 35），相容 Android 12～15 |
| UI | Material Design 3、ViewBinding、RecyclerView |
| 非同步 | Kotlin Coroutines + StateFlow/SharedFlow |
| 深色模式 | 支援（跟隨系統，`Theme.Material3.DayNight`） |

## 版本資訊

| 工具 | 版本 |
|---|---|
| Android Studio | Koala (2024.1.1) 或更新版本皆可 |
| Android Gradle Plugin (AGP) | 8.5.2 |
| Gradle | 8.7（已內附 wrapper，見下方） |
| Kotlin | 1.9.24 |
| compileSdk / targetSdk | 35 |
| minSdk | 26 |
| JDK | 17（Android Studio 內建的 JBR 即可，不需另外安裝） |

若開啟專案時 Android Studio 提示「有更新版本的 AGP/Gradle/Kotlin 可用」，可以放心接受自動升級，不影響本專案架構。

## 開啟專案

1. 開啟 Android Studio → **Open** → 選擇本資料夾（`BluetoothTerminalReceiver`）。
2. 等待 Gradle Sync 完成（首次會下載 Gradle 8.7 + AGP + 相依套件，需要網路）。
3. 若 Sync 卡在「Gradle wrapper 遺失」相關錯誤：
   - 本專案已內附完整的 `gradle/wrapper/gradle-wrapper.jar`（官方 Gradle 8.7 版），正常情況不會發生此問題。
   - 若仍發生（例如檔案在傳輸過程被過濾），Android Studio 會顯示一個「Create Gradle wrapper」或「Migrate to Gradle wrapper」的修復按鈕，點下去即可自動補齊；或自行安裝 Gradle 後於專案根目錄執行 `gradle wrapper --gradle-version 8.7`。

## Build

- 指令列（於專案根目錄）：

```bash
./gradlew assembleDebug
```

Windows 上請用 `gradlew.bat assembleDebug`（或直接在 Android Studio 內按 **Build > Make Project**）。

- 產出的 APK 位置：`app/build/outputs/apk/debug/app-debug.apk`

## 安裝 APK

- **透過 Android Studio**：接上手機（需開啟開發者選項 + USB 偵錯）或啟動模擬器，點工具列的 **Run ▶**。
- **手動安裝**：

```bash
adb install -r app/build/outputs/apk/debug/app-debug.apk
```

## 如何掃描、配對及連線 HC-05

1. 開啟手機藍牙（App 會偵測藍牙未開啟時顯示「開啟藍牙」按鈕，點下去會跳出系統對話框）。
2. 開啟 App 後會請求藍牙相關權限（Android 12+ 為 `BLUETOOTH_SCAN`/`BLUETOOTH_CONNECT`；Android 11 及以下為定位權限），請允許。
3. 若 HC-05 尚未配對：
   - 點「掃描裝置」，稍候幾秒，HC-05 會出現在「附近未配對裝置」清單（預設出廠名稱通常是 `HC-05`，配對密碼多為 `1234` 或 `0000`，由系統的配對彈窗輸入）。
   - 點該裝置旁的「配對」按鈕，依系統提示完成配對（可能跳出系統的 PIN 輸入視窗）。
   - 配對成功後，裝置會自動移到「已配對裝置」清單，不需要重開 App。
4. 點「已配對裝置」清單中的 HC-05 項目即可連線；連線狀態會即時顯示（連線中 → 已連線，或連線失敗時顯示原因）。
5. 連線成功後，HC-05/從機端透過 UART 送出的資料會即時顯示在「接收資料」區，並自動捲動到最下方。
6. 「接收資料」標題列右邊的 **ASCII / HEX** 切換鈕可以改變顯示方式：ASCII 是 UTF-8 解碼後的文字（適合看得懂的字串），HEX 是每 8 bytes 一列的十六進位傾印（適合看原始二進位資料、除錯資料是否被切斷或編碼錯誤）。切換時會用已收到的完整原始位元組重新渲染，不會遺漏先前收到的資料。
7. 想停止時按「中斷連線」；App 只會讀取資料，**不提供任何傳送/輸入功能**。
8. 「清除」按鈕可清空目前畫面上的接收紀錄（不影響連線本身）。
9. 已配對裝置列右邊的「取消配對」按鈕可以直接在 App 內解除配對，不需跳去系統藍牙設定。

## Android 版本的權限差異

| Android 版本 | 需要的權限 | 說明 |
|---|---|---|
| 12 以上（API 31+） | `BLUETOOTH_SCAN`（`neverForLocation`）、`BLUETOOTH_CONNECT` | 這兩個都是執行期權限，App 只用掃描結果來列出/連線裝置，不會拿掃描結果推算實體位置，因此 `BLUETOOTH_SCAN` 標記了 `neverForLocation`，**不需要**額外要求定位權限。 |
| 11 以下（API ≤ 30） | `BLUETOOTH`、`BLUETOOTH_ADMIN`（安裝時授予的一般權限）＋ `ACCESS_FINE_LOCATION`（執行期權限） | 這個範圍的 Android，經典藍牙掃描（`startDiscovery`）在系統層級就是要求要有定位權限，即使 App 完全不讀取 GPS，這是作業系統的限制，並非本 App 的設計。 |

使用者拒絕權限時，App 會顯示提示訊息（Snackbar），並停用需要該權限的功能（例如掃描按鈕），**不會 crash**。

## 常見連線失敗排除方法

| 現象 | 可能原因 / 排除方法 |
|---|---|
| 掃描不到 HC-05 | 確認 HC-05 通電、藍牙 LED 快閃（表示未配對/未連線狀態）；靠近一點；確認已授予掃描權限；部分手機掃描需要開啟「定位服務」總開關（僅 Android 11 以下）。 |
| 點「配對」沒反應或配對失敗 | 確認 HC-05 沒有被其他裝置（含電腦）佔用連線中；重新對 HC-05 斷電重開再試；配對 PIN 預設常見為 `1234` / `0000`。 |
| 已配對但連線失敗（RFCOMM connect 失敗） | HC-05 同時間只能與一台裝置建立 RFCOMM 連線，確認沒有其他裝置已經連著它；確認 HC-05 已離開「AT 模式」（AT 模式下不接受一般連線）；到系統藍牙設定中「取消配對」該裝置後，在 App 內重新配對一次再連線。 |
| 連線後很快「連線中斷」 | 檢查供電是否穩定（HC-05 電壓不足時會斷線）；距離過遠或有遮蔽；同時間有太多藍牙裝置造成干擾。 |
| 收到的中文/特殊字元亂碼 | 正常情況下不應發生 —— App 內建的解碼器會處理封包被切割在多位元組 UTF-8 字元中間的狀況；如果仍亂碼，請確認 HC-05 端送出的資料本身就是 UTF-8 編碼（例如發送端若用 Big5 編碼送出中文，App 端目前只支援 UTF-8，會需要調整發送端編碼）。 |
| 旋轉螢幕後連線斷掉 | 不應發生 —— 連線狀態由 ViewModel 持有，並在 Activity 重建（旋轉）時繼續存活；如遇到請回報，可能是特定手機廠商的省電機制關閉了 App。 |
| App 顯示「此裝置不支援藍牙」 | 該手機/模擬器沒有藍牙硬體（多數模擬器如此），請改用實體裝置測試。 |
| 已確認裝置未配對、掃描按鈕也有反應，但「附近未配對裝置」永遠是空的 | 曾在一支 Android 16 / One UI 實機上實測到：`BroadcastReceiver` 用 `Context.RECEIVER_NOT_EXPORTED` 註冊時，系統完全不會送達 `ACTION_FOUND`/`ACTION_DISCOVERY_STARTED` 等廣播（其他系統元件收得到，唯獨這個 App 收不到），改用 `Context.RECEIVER_EXPORTED` 註冊後解決。目前程式碼已經是 `RECEIVER_EXPORTED`；如果自行修改過這段程式碼又遇到同樣症狀，這是優先排查方向。 |

## 專案結構

```
app/src/main/java/com/btreceiver/terminal/
├─ bluetooth/
│  ├─ BluetoothScanner.kt              # 掃描 / 已配對裝置查詢
│  ├─ BluetoothConnectionManager.kt    # RFCOMM 連線、只讀資料迴圈，emit 原始 bytes
│  └─ BluetoothBroadcastReceiver.kt    # 系統藍牙廣播（發現裝置/配對狀態/藍牙開關）
├─ model/
│  ├─ BluetoothDeviceItem.kt
│  ├─ ConnectionState.kt
│  └─ DisplayMode.kt                   # ASCII / HEX 顯示模式
├─ repository/
│  └─ BluetoothRepository.kt           # 唯一資料來源，整合上述三者；配對/取消配對
├─ ui/
│  ├─ MainActivity.kt
│  ├─ BluetoothDeviceAdapter.kt
│  └─ ReceivedLineAdapter.kt
├─ viewmodel/
│  └─ BluetoothViewModel.kt            # 原始 bytes → ASCII 斷行 / HEX 傾印，切換模式時重新渲染
└─ utils/
   ├─ PermissionUtils.kt               # 依 API 版本判斷所需權限
   └─ IncrementalUtf8Decoder.kt        # 處理多位元組字元被封包切斷的狀況（ASCII 模式用）
```

## 設計說明（為什麼這樣做）

- **只接收、不傳送**：`BluetoothConnectionManager` 只開啟 `socket.inputStream`，從未取得或使用 `outputStream`，UI 上也沒有輸入框與傳送按鈕。
- **中文/Unicode 不會因封包切割而亂碼**：`IncrementalUtf8Decoder` 用 `CharsetDecoder` 搭配 `ByteBuffer.compact()`，把一次 socket 讀取中「解不完整」的尾端位元組留到下一次讀取再解碼，而不是直接丟給 `String(bytes)` 硬解。
- **旋轉/重建安全**：連線、Socket、讀取 coroutine 都掛在 `BluetoothViewModel`（存活於 Activity 重建之間），只有在 `onCleared()`（App 真正離開該畫面）才會關閉 Socket、取消 coroutine、解註冊 BroadcastReceiver。
- **BroadcastReceiver 不會重複註冊/解註冊**：`BluetoothBroadcastReceiver.register/unregister` 內有旗標保護，且 `unregisterReceiver` 包在 try/catch 內。
- **不會因未授權/未配對而 crash**：所有需要權限的 API 呼叫（`bondedDevices`、`startDiscovery`、`createBond`、`createRfcommSocketToServiceRecord` 等）都包在 try/catch `SecurityException`，並在 UI 層先做權限檢查與請求流程；對未配對裝置只顯示「配對」按鈕，不會讓使用者直接嘗試連線。
- **ASCII/HEX 切換不遺漏資料**：`BluetoothConnectionManager` 只 emit 原始 `ByteArray`，完全不在這一層做文字解碼；`BluetoothViewModel` 保留完整的原始位元組（`rawBytesBuffer`），切換顯示模式時用保留的位元組重新跑一次對應的格式化邏輯，而不是只格式化「切換之後」收到的新資料。
- **取消配對用 reflection**：`BluetoothDevice.removeBond()` 不是公開 SDK API，`BluetoothRepository.unpairDevice()` 透過 reflection 呼叫；若未來某個 Android 版本把這個方法封鎖掉，會安全地回傳失敗並提示使用者改去系統藍牙設定操作，不會 crash。
