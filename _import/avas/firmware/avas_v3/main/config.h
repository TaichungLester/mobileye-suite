/**
 * AVAS 系統全域參數 — V3（AW-S24FS-P 喇叭 RS485 + 固定單曲 AW001）
 *
 * 所有可調參數集中在此。
 */

#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define FIRMWARE_VERSION "3.0.0-rs485-speaker"

// ===== GPIO 接腳分配 =====
// 車輛 CAN (TWAI 內建)
#define VEHICLE_CAN_TX_GPIO     5     // → SN65HVD230 TXD（listen-only 不發送，但仍要設定）
#define VEHICLE_CAN_RX_GPIO     4     // → SN65HVD230 RXD

// AW-S24FS-P 喇叭 RS485（ESP32 UART2 → 藍色 TTL轉RS485 模組 → 喇叭 白(A)/蓝(B)）
// ⚠⚠ 接線方向依模組款式而不同,換模組時務必實測,不可沿用：
//   現用【藍色 TTL轉RS485 模組】= 直通：ESP32 GPIO17(TX) → 模組 TXD  ★2026-08-04 實測確認★
//   舊款【紅色 TTL485-V2.0(MAX13487)】= 交叉：ESP32 GPIO17(TX) → 模組 RXD
//   兩家廠商對 TXD/RXD 的命名視角相反。接錯的症狀＝模組兩顆燈全不動、匯流排零位元組,
//   極易誤判成模組故障（此坑已耗掉整日,勿再重踩）。
#define AW_UART_TX_GPIO         17    // ESP32 TX → 藍色模組 TXD（直通！主訊號,只送）
#define AW_UART_RX_GPIO         18    // 不接（模組 5V 供電時其輸出接近 5V,不可直入 3.3V GPIO）
#define AW_RS485_DE_GPIO        16    // 自動流向模組無 DE 腳→空接;韌體仍輸出但無作用,無害
#define AW_UART_BAUD            9600  // S24FS 出廠預設 9600 8N1

// 狀態 LED
#define LED_STATUS_GPIO         15

// ===== 車輛 CAN 參數 =====
#define VEHICLE_CAN_BAUDRATE    250000        // 250kbps
#define VEHICLE_SPEED_CAN_ID    0x18FEBF0BU   // J1939 PGN65215 WSI (29-bit)
// 車速編碼：bytes0-1 LE 16-bit / 256 = km/h（詳見 docs/vehicle_can_spec.md）
// 備援：0x186（XCMG 私有，/64 km/h，11-bit）

// ===== AVAS 邏輯參數（可調） =====
// 播放範圍：1 ≤ 車速 ≤ 15 km/h 才播；停車(0) 與 >15 都靜音（以下列 #define 為準）
#define SPEED_START             1     // ≥ 此速度進入播放範圍
#define SPEED_MAX               15    // ≤ 此速度才播；> 此速度靜音
#define SPEED_MAX_HYST          0     // 上限遲滯=0：playing 時 >15 就停（防抖靠 STOP_DEBOUNCE_MS）
#define STOP_DEBOUNCE_MS        500   // 掉出範圍後維持多久才真的靜音（防 0/1 抖動）；
                                      // 車速=0 持續此時間才算「真的停車」(用來判斷換首)

// 單一音檔：固定播 AW001（客戶只要一個聲音,不輪播）
#define AW_TRACK                1

// 音量 0~31（實測上限 31）：目前用 28；上車現場再調 辦公室用5
#define AW_VOLUME               5

// ===== 任務週期 =====
#define LOGIC_TASK_PERIOD_MS    100        // AVAS 邏輯每 100ms 跑一次
#define WATCHDOG_TIMEOUT_MS     3000       // 3 秒沒收到車速 → fail-safe 靜音

// ===== 共用結構 =====
typedef struct {
    uint8_t audio_id;       // 0 = 停止/靜音；1~10 = AW001~AW010
    uint8_t volume;         // 0~28
} avas_cmd_t;

// ===== 共用 Queue（在 main.c 定義） =====
extern QueueHandle_t speed_queue;   // CAN reader → AVAS logic（mailbox，長度 1）
extern QueueHandle_t cmd_queue;     // AVAS logic → AW RS485 writer

#endif // CONFIG_H
