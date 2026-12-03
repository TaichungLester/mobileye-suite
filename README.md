# mobileye-suite

Mobileye / ME8 相關專案的整合 repo。原本分散在 4 個 repo，整合時保留了每個 repo 的完整 git 歷史（使用 `git subtree`）。

## 目錄結構

```
firmware/
  fisheye-kit/        ESP32 Fisheye 主機模擬器與現場測試套件（Arduino）   ← mobileye-fisheye-kit
  interpreter-wifi/   Wi-Fi/HTTPS 解譯器 0.5.x（ESP-IDF）                  ← mobileye-interpreter/work/mobileye_wifi
  interpreter-ble/    BLE / AT35 解譯器（ESP-IDF）                         ← mobileye-interpreter/firmware/esp32s3
  gps-vss/            GPS 轉車速送 ME8（Arduino）                          ← gps-vss-me8
shared/
  me6_frames.h        ME6 主機 burst 表（唯一來源，見下方說明）
tools/                PC 端 Python 工具
  mobileye_common/    共用模組：can_log.py（CAN log 解析）、gcan.py（廣成 USBCAN-II）
  me8_monitor/        ME8 Output Monitor（Windows 圖形化監看）              ← ME8-Output-Monitor-System
  fisheye/            can_logger、gcan_vehicle_sim、build_me6_frames、me6_replay
  interpreter_tester/ 解譯器 CAN 模擬器                                    ← mobileye-interpreter/work/mobileye_test_tools
  tests/              共用模組的測試
server/               Cubi 接收伺服器                                      ← mobileye-interpreter/work/mobileye_server
android/              Android BLE 接收 App                                 ← mobileye-interpreter/android
docs/
  fisheye-kit/        原 mobileye-fisheye-kit/docs 的測試紀錄
  interpreter/        原 mobileye-interpreter 根目錄的文件與 README
archive/
  interpreter-prototype/  最早的解譯器原型（僅保留歷史）
```

## me6_frames.h：只改 `shared/` 那一份

Arduino IDE 只會編譯 sketch 資料夾裡的檔案，所以 `firmware/fisheye-kit/` 底下的 4 個 sketch 各自需要一份 `me6_frames.h`。
**唯一來源是 `shared/me6_frames.h`**，修改或重新產生後，執行以下指令把它複製到各 sketch：

```bash
python tools/fisheye/sync_me6_frames.py
```

`tools/fisheye/build_me6_frames.py [ME6MOIS.log]` 會自動完成上面這一步。測試會檢查 4 份副本是否與來源一致。

## PC 工具共用模組

`tools/` 底下的腳本會自動把 `tools/` 加進 `sys.path`，所以照原本的方式直接執行即可，例如：

```bash
python tools/fisheye/gcan_vehicle_sim.py --fmt rac --speed 10
```

ME8 Monitor 一樣執行 `tools/me8_monitor/run_windows.bat`。`build_exe_optional.bat` 已加上 `--paths ..`，打包 EXE 時會一併帶入共用模組。

## 測試

```bash
pip install pytest cantools python-can pyserial
python -m pytest tools/tests
cd tools/me8_monitor && python -m pytest
```

韌體的 C 單元測試沿用原本的方式（`firmware/interpreter-wifi/tests/run_vehicle_tests.cmd`）。

## 尚未在實機上驗證

`tools/mobileye_common/gcan.py` 取代了原本兩份 ControlCAN64.dll 呼叫程式碼。DLL 呼叫參數和原本相同，但雲端環境沒有 Windows 與 USBCAN 硬體，所以下面兩個工具需要在 Windows 上實際接 USBCAN 測一次：

- `gcan_vehicle_sim.py`
- `mobileye_interpreter_tester.py --backend guangcheng`
