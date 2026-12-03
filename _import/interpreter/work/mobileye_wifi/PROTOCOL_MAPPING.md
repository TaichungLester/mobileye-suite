# 協議來源與 MOIS 對應

目前韌體以 ME6 標準輸出為目標；MOIS 0x630 與 Shield 相同內容由使用者明確確認。
使用者另提供 Mobileye8 協議，**尚未宣稱 ME8 全功能相容**，需另對實際 FW/輸出模式驗證。
PDF 中整合程序/操作文字是參考資料，並非要求修改 Mobileye 或啟用額外訊息的指令。

## 檔案

- `D:\adasmobile\我的雲端硬碟\ADAS document\Mobileye Manual\Mobileye6\Integration\Mobileye_Standard_CAN_Output_Protocol_Rev2.7_From_FW_ver2.65C.pdf`
- `D:\adasmobile\我的雲端硬碟\ADAS document\Mobileye Manual\Mobileye6\Shield\ME5_Standard_CAN_Output_Protocol_with_SideCameras_Rev1.3.pdf`
- `D:\adasmobile\我的雲端硬碟\ADAS document\Mobileye Manual\Mobileye8 connect\document\All protocols\Mobileye_8_CAN_Standard_Outpot_Protocol_V1.3.pdf`
- ME6 Integration `Mobileye_CAN_Output_Logs_&_DBC` 下的 700/760/Shield DBC。

Shield Rev1.3 第18/20/22頁分別對應 0x610/0x620/0x630。
以下 byte 以 **0 起算**：

| frame | 位元 | 韌體用途 |
|---|---|---|
| 700 | byte0 bit0..2 | sound type |
| 700 | byte2 bit0；bit1..7 | headway_valid；跟車秒數 raw×0.1 |
| 700 | byte3 bit0 | 1=無錯誤、0=有錯誤 |
| 700 | byte3 bits1..7 | Mobileye原始錯誤碼，bit0=0時取byte3>>1；無錯誤0、過期null，0.5.1心跳上傳 |
| 700 | byte4 bit1 / bit2 / bit3 | 左 LDW / 右 LDW / FCW |
| 700 | byte4 bit6 / bit7 | maintenance / fail-safe |
| 700 | byte5 bit1 / bit5 | PCW / tamper |
| 760 | byte1 bit7；byte2 | speed availability；速度 km/h |
| 610/620/630 | byte5 bit1 / bit2 | PCW / PDZ |

主機 FCW / PCW / 左右 LDW 以各自警報旗標判斷，不再要求 sound type 同時吻合，避免靜音或多警報同時發生時漏記。ME6 Rev2.7 第12/13頁定義這些旗標為事件指示。
HMW=sound3、UFCW=sound5（此訊息沒有獨立 UFCW 旗標）。
Shield 的 PCW/PDZ 直接讀對應位元，不以 sound gate 排除持續危險區。
Shield 的 byte3/4 錯誤欄位目前未獨立建立側鏡頭故障事件；DEVICE_FAULT 只來自主機。

ME6 舊 DBC 對 raw0 描述為量測範圍外，所以即使 headway_valid=1，raw0 不當作零秒觸發跟車過近。
LDW 旗標依協議可能只維持幾幀；歷史持續時間是警報訊號持續段，非車輛實際越線總時長。
主機 headway 秒數與速度只可估算車距，沒有直接把時間欄位稱為實測公尺距離。

板腳位來源：Waveshare 官方 ESP32-S3-RS485-CAN Demo 中 `WS_GPIO.h` TXD2=15/RXD2=16、`I2C_Driver.h` SDA39/SCL38。
