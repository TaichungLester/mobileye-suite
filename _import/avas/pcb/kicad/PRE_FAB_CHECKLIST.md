# 投板前檢核表

## A. 必量尺寸（未完成不得 release Gerber）

- [ ] U1 ESP32 板長、板寬、兩排針中心距、每排 22 pin 的 Pin 1 方向。
- [ ] U1 USB-C 插座伸出量與兩側至少 10 mm 插拔空間。
- [ ] U2 XL1509 板長/寬、四焊孔 X/Y 座標、VIN/VOUT 實際順序。
- [ ] U3 VP230 模組 Pin 1、實際腳序、板框與高件位置。
- [ ] U4 藍色 RS485 模組 TTL 側與 A/B 側孔距、Pin 1、板框與高件位置。
- [ ] J1~J4 預定採購料號與 datasheet drill/courtyard。
- [ ] 防水盒內徑、四柱座標、柱徑/高度、PG 接頭方向與可用高度。
- [ ] 壓板／RTV 固定方案不遮 USB-C、不壓到模組高件。

## B. 電氣核對

- [ ] GPIO17 → U4 TXD（藍色模組直通）。
- [ ] U4 RXD、GPIO16、GPIO18 不接。
- [ ] U3 = 3.3V；U4 = 5V。
- [ ] D1 SR560 陽極接 VIN_RAW、色環陰極接 +24V。
- [ ] +24V 同時送 U2 VIN+ 與 J3-4 喇叭紅線。
- [ ] 所有 GND 共地；J2-3、J3-3、J4-2 均接 GND。
- [ ] R8、R9、D2 在 assembly BOM 標 DNP。
- [ ] F1 3A 明確標在線束圖，不列入 PCB assembly。

## C. Layout / 製造

- [ ] 2-layer FR-4 1.6 mm / 1 oz；板框已依盒體調整。
- [ ] +24V 與主要回流 GND 最窄 1.5 mm；+5V 最窄 0.8 mm。
- [ ] Bottom GND plane 完整、不切割；高電流回流不穿過 CAN/RS485 區。
- [ ] XL1509 放板角；CAN/RS485 不從其下方走、不與 power 長距離平行。
- [ ] CANH/L 與 RS485_A/B 各自成對、固定間距、短走線。
- [ ] D1 周圍留散熱銅與安全間距。
- [ ] 所有鎖定端子可插拔、螺絲方向可操作。
- [ ] 絲印含每一 pin 的功能、極性、線色、板版號、序號框、D1 色環方向。
- [ ] 三防漆遮蔽區：全部端子、母座、USB-C、測試點。
- [ ] ERC/DRC 無未解釋 violation；Gerber 與 drill 以 viewer 複查。

## D. 打樣驗收

- [ ] 未插 U1 時，24V 正接：TP2 = 4.75~5.25V，LED2 亮。
- [ ] 壞品板反接：TP2 = 0V、無發熱/冒煙。
- [ ] 插 U1 後：TP3 = 3.3V。
- [ ] CAN self-test 10/10，錯誤計數器為零。
- [ ] 完整鏈路 0→20→0 km/h：1~15 播 AW001，>15 與 0 靜音。
- [ ] RS485 幀：播放 `01 51 01 00 1C 4D 02`；停止 `01 51 00 00 1C 4C 02`。
- [ ] CAN 中斷 3 秒 watchdog 靜音；24 h 燒機通過。
- [ ] 量產韌體 `VEHICLE_CAN_DEBUG_NORMAL_MODE = 0`（listen-only）。

