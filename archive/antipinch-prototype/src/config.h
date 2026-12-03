#pragma once
// ===================== 所有現場參數集中在這裡 =====================

// ---- 裝置 / 網路 (出廠預設值) ----
// 首次開機用這些值；在設定熱點存過之後改用 NVS 裡保存的值。OTA 只寫程式分區，不會覆蓋 NVS。
// 裝置編號預設 ADAS_<MAC後六碼>，可在設定網頁改成車號
#define DEF_WIFI_SSID    "CS-BUS-WIFI"       // 車上 4G 路由器的 Wi-Fi
#define DEF_WIFI_PASS    ""                  // 車隊密碼不進 Git，燒錄前在本機填入
#define DEF_MQTT_HOST    "mqtt.example.com"
#define DEF_MQTT_PORT    1883
#define DEF_MQTT_USER    ""
#define DEF_MQTT_PASS    ""
#define MQTT_TOPIC_BASE  "fleet"             // => fleet/<裝置編號>/status | event | online | cmd | ota

// ---- 設定熱點 (正常開機後按住 BOOT 約 3 秒) ----
#define BOOT_BTN_PIN     0
#define BOOT_HOLD_MS     3000
#define AP_PREFIX        "ADAS_"             // 熱點名稱 ADAS_<MAC後六碼>，網址 http://192.168.4.1
#define AP_PASS          "adas123456"
#define ADMIN_USER       "admin"
#define ADMIN_PASS       "admin123456"
#define AP_TIMEOUT_MS    600000              // 10 分鐘沒存檔 => 關熱點、重開機回正常模式
#define NTP_SERVER       "pool.ntp.org"
#define TZ_INFO          "CST-8"             // 台灣時區

// ---- 腳位 (請依實際模組 schematic 確認) ----
// Waveshare ESP32-S3-RS485-CAN 參考：CAN TX=GPIO15 / RX=GPIO16，RS485 TX=17 / RX=18 / EN=21
#define CAN_TX_PIN       15
#define CAN_RX_PIN       16
// MOIS 是 TTL UART，不能接 RS485 端子，接模組外露的 GPIO1/2
#define MOIS_RX_PIN      1                   // GPIO1 <- MOIS 的 TX
#define MOIS_TX_PIN      2                   // GPIO2 -> MOIS 的 RX (協議目前只有相機單向送出，可不接)
#define MOIS_BAUD        19200

// ---- MOIS (SAI-623N UART 協議 250403) ----
#define MOIS_ENABLED     0                   // 0=先不接 MOIS (等廠商資訊)，上報不帶 mois 欄位
#define MOIS_TIMEOUT_MS  3000                // 超過這麼久沒收到合法封包 => 判定離線 (請實測相機發送週期後調整)

// ---- 二代防夾 CAN (王班長定義) ----
#define CAN_BITRATE_250K 1                   // 1=250k (廠商確認)，0=500k
// 1=只聽不發不 ACK，不干擾車上 CAN。車上有其他 ECU 會回 ACK。
// 注意：桌上只有防夾 + ESP32 時沒人回 ACK，防夾會一直重送/錯誤，桌測請設 0 (正常模式會回 ACK)
#define CAN_LISTEN_ONLY  1
#define AP_CAN_ID        0x18FFA1D9          // 29-bit extended ID, DLC 8, 約 50ms 一次
// 廠商確認 byte、bit 都從 1 起算：「BYTE 1 BIT 2」=> data[0] 的 0x02
#define AP_BYTE_INDEX    0
#define AP_BIT_INDEX     1
// CAN Counter：Byte 7 bit1~4 => data[6] 低 4 bits，00~0F 循環
#define AP_CNT_BYTE_INDEX 6
#define AP_CNT_MASK       0x0F
#define AP_CNT_STUCK_FRAMES 5                // counter 連續 5 包不變 => 判定防夾當機 (還在送但沒在跑)
#define AP_TIMEOUT_MS    500                 // 50ms 週期，連續 10 包沒收到 => 離線

// ---- OTA ----
#define FW_VERSION       "1.0.0"             // 每次發版要改，上報在 gw.fw
#define OTA_ALLOW_HTTP   0                   // 0=只接受 https:// 韌體網址
// 韌體伺服器的根憑證 (PEM)。留空字串 => 不驗證伺服器憑證，只靠 SHA256 確保韌體內容沒被改
#define OTA_CA_CERT      ""
#define OTA_VERIFY_TIMEOUT_MS 300000         // 新韌體開機 5 分鐘內連不上 MQTT => 自動退回舊版

// ---- 現場偵錯 (USB 序列埠 115200) ----
#define DEBUG_RAW         1                  // 1=即時印出每一包防夾 CAN / MOIS UART 原始資料
#define DEBUG_CAN_ALL_IDS 1                  // 1=收 CAN 上所有 ID，每 10 秒列出 ID 統計 (看匯流排上還有誰)；正式上線設 0

// ---- 上報 ----
#define STATUS_PERIOD_MS 10000               // 週期心跳
#define EVENT_MIN_GAP_MS 200                 // 狀態變化事件最小間隔，避免人體偵測抖動洗版
