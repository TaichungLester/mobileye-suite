# mobileye-suite

Mobileye / ME8 與車用 ESP32 相關專案的整合 repo。原本分散在 7 個 repo，整合時保留了每個 repo 的完整 git 歷史（使用 `git subtree`）。

## 目錄結構

```
firmware/
  fisheye-kit/        ESP32 Fisheye 主機模擬器與現場測試套件（Arduino）   ← mobileye-fisheye-kit
  interpreter-wifi/   Wi-Fi/HTTPS 解譯器 0.5.x（ESP-IDF）                  ← mobileye-interpreter/work/mobileye_wifi
  interpreter-ble/    BLE / AT35 解譯器（ESP-IDF）                         ← mobileye-interpreter/firmware/esp32s3
  gps-vss/            GPS 轉車速送 ME8（Arduino）                          ← gps-vss-me8
  antipinch-wifi/     巴士防夾 Wi-Fi 閘道（ESP-IDF，從 interpreter-wifi 分出）← antipinch-gateway/antipinch_wifi
  avas-v3/            AVAS 低速警示音，量產模組配線版（ESP-IDF）⚠️ 見下方  ← avas-can/firmware/avas_v3
  avas-v3-waveshare/  AVAS 低速警示音，Waveshare 板版（ESP-IDF）           ← avas-can/firmware/avas_v3_waveshare
hardware/
  avas-pcb/           AVAS v3 carrier board（KiCad）                        ← avas-can/pcb
shared/               多個韌體共用、但必須各放一份副本的檔案（唯一來源，見下方說明）
  me6_frames.h        ME6 主機 burst 表
  mois/               MOIS（航銓 SAI-623N）UART 解析
tools/                PC 端 Python 工具
  mobileye_common/    共用模組：can_log.py（CAN log 解析）、gcan.py（廣成 USBCAN-II）
  me8_monitor/        ME8 Output Monitor（Windows 圖形化監看）              ← ME8-Output-Monitor-System
  fisheye/            can_logger、gcan_vehicle_sim、build_me6_frames、me6_replay
  interpreter_tester/ 解譯器 CAN 模擬器                                    ← mobileye-interpreter/work/mobileye_test_tools
  mois_capture/       MOIS UART 現場錄製工具（Arduino + Python）           ← antipinch-gateway/tools/mois_capture
  avas/               AVAS 現場 CAN 紀錄工具                               ← avas-can/tools
  sync_shared.py      把 shared/ 的檔案複製到各韌體資料夾
  tests/              共用模組的測試
server/               Cubi 接收伺服器                                      ← mobileye-interpreter/work/mobileye_server
android/
  MobileyeDataReceiver/      Android BLE 接收 App                          ← mobileye-interpreter/android
  BluetoothTerminalReceiver/ Android 藍牙 SPP 終端接收 App                 ← BluetoothTerminalReceiver
docs/
  fisheye-kit/        原 mobileye-fisheye-kit/docs 的測試紀錄
  interpreter/        原 mobileye-interpreter 根目錄的文件與 README
  antipinch/          原 antipinch-gateway 的 README
  avas/               原 avas-can 的文件（AVAS v3、Mobileye 資料單元）
archive/
  interpreter-prototype/  最早的解譯器原型（僅保留歷史）
  antipinch-prototype/    防夾閘道的 Arduino/PlatformIO 原型（不再維護）
```

## shared/：只改 `shared/` 那一份

Arduino IDE 和 PlatformIO 只會編譯 sketch / `src` 資料夾裡的檔案，所以共用的檔案必須在每個專案各放一份：

| 唯一來源 | 副本位置 |
|---|---|
| `shared/me6_frames.h` | `firmware/fisheye-kit/` 底下 4 個 sketch |
| `shared/mois/mois.h`、`mois.cpp` | `tools/mois_capture/`、`archive/antipinch-prototype/src/` |

**只改 `shared/` 裡的那一份**，改完後執行以下指令，把它複製到各副本位置：

```bash
python tools/sync_shared.py
```

`tools/fisheye/build_me6_frames.py [ME6MOIS.log]` 會自動完成上面這一步。測試會檢查所有副本是否與來源一致。

## ⚠️ AVAS：量產版缺少三個實車修正

`firmware/avas-v3`（量產版，3.0.0）沒有 `firmware/avas-v3-waveshare`（3.1.0）的三個實車修正：車速抖動、靜音重送、播放閉迴路。
詳細內容見 [docs/avas/README_repo.md](docs/avas/README_repo.md)。這次整合**刻意沒有修改**這兩份程式碼，等確認後再處理。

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
