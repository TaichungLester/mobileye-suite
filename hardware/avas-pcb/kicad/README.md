# AVAS V3 Carrier Board — KiCad 10 工程

本工程依 `../PCB_SPEC.md` v5.0 與 `../../wiring.md` v3.2 建立，電氣架構為已完成桌測的「市售模組全部上板」版本。

## 交付狀態

- `AVAS_V3_CARRIER.kicad_pcb`：已由 KiCad 10 成功讀取、升級及出圖的 100 × 80 mm、2 層 placement/routing starter，含端子、模組座與 M3 孔。
- `AVAS_V3_CARRIER_pcb.pdf` / `.svg`：KiCad CLI 實際輸出的 placement review 圖。
- `PINOUT.csv`：所有模組及外部端子的 pin/net 對照。
- `BOM.csv`：打樣 BOM；DNP 元件已標示。
- `PRE_FAB_CHECKLIST.md`：發包前必須完成的實物尺寸與機構確認。

原理圖目前以既有 `../schematic_avas_v3.svg`、本目錄 `PINOUT.csv` 與 `../PCB_SPEC.md` 第 5 節網表為依據。沒有在缺少四個模組實物 pin spacing 時假造 release-ready symbol/footprint；量測後再建立正式 `.kicad_sch` 並由 schematic 更新 PCB。

## 重要限制

這是 **工程草案，不可在未核對實物尺寸前直接投板**。現有 V3 資料未提供以下尺寸：

1. 副廠 ESP32-S3-DevKitC-1 N16R8 的兩排針實際間距、USB-C 端位置及板長。
2. 藍色 TTL-RS485 模組的板框、兩側排針位置及 pin pitch。
3. CJMCU/WCMCU-230 與 XL1509 模組的實際孔距。
4. 防水盒內徑、M3 柱位與進線方向。

PCB 內的模組 footprint 是依文件中的名義尺寸與 2.54 mm 排針建立；收到實物量測值後應修訂 footprint、板框與固定孔，才可進入 Gerber release。

## 已鎖定的電氣重點

- GPIO17 → 藍色 RS485 模組 `TXD`，是直通，不是 RXD。
- RS485 模組 RXD、ESP32 GPIO16/GPIO18 刻意不接。
- VP230 模組供電為 3.3 V；RS485 模組供電為 5 V。
- F1 3 A 在線束／車輛端，不在 PCB。
- D1 SR560 在 24 V 分歧前，陰極朝板內 +24V。
- R8(CAN 120 Ω)、R9(RS485 120 Ω)、D2(CAN TVS) 預設 DNP。
- 喇叭由 +24V 直供，不經 ESP32 開關。

## 建議工作流程

1. 依 `PRE_FAB_CHECKLIST.md` 量測四個模組與外殼。
2. 在 KiCad 更新 footprint 與固定孔。
3. 建立正式 KiCad 原理圖與實測 footprint，再由原理圖同步更新 PCB。
4. 完成佈線：24V/GND 1.5 mm、5V 0.8–1.0 mm、3V3 0.4 mm、訊號 0.25–0.3 mm。
5. 填滿底層完整 GND plane，保持 CAN/RS485 成對且遠離 XL1509。
6. 跑 ERC/DRC，確認無未解釋錯誤後才輸出 Gerber。
