/**
 * AVAS 系統全域參數 — V3 / Waveshare ESP32-S3-RS485-CAN 版
 *
 * ⚠ 這是「Waveshare 現成板」分支，不是量產的模組配線版。
 *   量產版（2026-08-04 完整鏈路桌測驗證通過）在 C:\espvas_firmware_v3，勿混用。
 *
 * 與量產版的差異只有腳位，邏輯完全相同：
 *   CAN TX  5  → 15   （板上固定，接數位隔離器 → TJA1051T/3）
 *   CAN RX  4  → 16   （同上）
 *   RS485 DE 16 → 21  ★最重要：16 在本板是 CAN RX，
 *                       舊值會讓 ESP32 輸出對打隔離器輸出（推挽對衝，會傷硬體）
 *   LED     15 → 4    （15 在本板是 CAN TX；LED 目前全專案未使用，僅避免誤用）
 *   RS485 TX/RX 17/18 不變（剛好與本板一致）
 *
 * ⚠ 上電前的硬體檢查：
 *   1. 拔掉 CAN 120Ω 跳線帽（第17項）—— listen-only 掛在 Mobileye CAN Reader 分支，不需終端
 *   2. 先拔掉 RS485 120Ω 跳線帽（第16項），喇叭通訊不穩再插回試
 *   3. 24V 直接進端子台（7~36V 範圍內）；喇叭 24V 直入不經本板
 *
 * ⚠ 行為差異：本板用 SP3485EN，**不是**自動方向收發器。
 *   量產版的藍色模組是自動方向，DE 從未真正作用過；本板 DE 會真的生效，
 *   這條路徑是第一次被執行，務必實測喇叭確有反應，不可假設。
 *
 * 所有可調參數集中在此。
 */

#ifndef CONFIG_H
#define CONFIG_H

#include <stdbool.h>
#include <stdint.h>
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define FIRMWARE_VERSION "3.1.0-ws-rs485can-ack"

// ===== GPIO 接腳分配 =====
// 車輛 CAN (TWAI 內建)
// ⚠ Waveshare 板上固定腳位，不可改（接數位隔離器 → TJA1051T/3，未拉到排針）
#define VEHICLE_CAN_TX_GPIO     15    // 板上固定（量產版為 5）
#define VEHICLE_CAN_RX_GPIO     16    // 板上固定（量產版為 4）

// AW-S24FS-P 喇叭 RS485（板載 SP3485EN，經數位隔離，直接出端子台 A+/B−）
// 本板是板上收發器，沒有「模組 TXD/RXD 命名視角相反」的問題 ——
// 量產版那個「藍色模組直通 / 紅色模組交叉」的坑在這裡不存在，接線只有 A+ 對 A、B− 對 B。
//   喇叭 白(A) → 端子 A+ ；喇叭 蓝(B) → 端子 B− ；喇叭 24V/0V 走車輛端，不經本板。
#define AW_UART_TX_GPIO         17    // 板上固定（與量產版同號，純屬巧合）
#define AW_UART_RX_GPIO         18    // 板上固定；隔離側有接，可讀回（量產版為空接）
#define AW_RS485_DE_GPIO        21    // ★ 板上固定。量產版是 16，但 16 在本板是 CAN RX：
                                      //   舊值會把 ESP32 設成輸出去對打隔離器的輸出（推挽對衝，
                                      //   數十 mA，會傷硬體）。改板時第一個要確認的就是這行。
                                      //   本板 SP3485EN 非自動方向 → DE 會真正作用（見檔頭）
#define AW_UART_BAUD            9600  // S24FS 出廠預設 9600 8N1

// 狀態 LED（目前全專案未使用；15 在本板是 CAN TX，改指到排針上的空腳避免誤用）
#define LED_STATUS_GPIO         4     // 排針可用腳為 IO3~IO14（量產版為 15）

// ===== 車輛 CAN 參數 =====
// ===== ★ 車型選擇（改這一行切換）=====
//   0 = XCMG XPT75E3（萬海）  —— 已驗證
//   1 = SANY STT4500E3-D（亞勁）—— 已驗證
#define VEHICLE_MODEL           1

#define VEHICLE_CAN_BAUDRATE    250000        // 250kbps（兩車型相同）
#if VEHICLE_MODEL == 0
  // --- XCMG XPT75E3 ---
  #define VEHICLE_SPEED_CAN_ID  0x18FEBF0BU   // J1939 PGN65215 WSI (29-bit)
#else
  // --- SANY STT4500E3-D（來源：亞勁/AVAS通信協定_STT4500_給亞勁.docx v1.0）---
  //   PGN 0xEF4A、優先級 6、SA 0xEF、8 bytes、100ms、250kbps（車廠確認）
  //   車速 = (byte4<<8 | byte3) × 0.1 km/h   ← 文件為 1-based，即 data[3]<<8|data[2]
  #define VEHICLE_SPEED_CAN_ID  0x18EF4AEFU   // J1939 PGN 0xEF4A (29-bit)
#endif
// 車速編碼：bytes0-1 LE 16-bit / 256 = km/h（詳見 docs/vehicle_can_spec.md）
// 備援：0x186（XCMG 私有，/64 km/h，11-bit）

// ===== AVAS 邏輯參數（可調） =====
// 播放範圍：1 ≤ 車速 ≤ 15 km/h 才播；停車(0) 與 >15 都靜音（以下列 #define 為準）
#define SPEED_START             1     // ≥ 此速度進入播放範圍
#define SPEED_MAX               15    // ≤ 此速度才播；> 此速度靜音
#define SPEED_MAX_HYST          0     // 上限遲滯=0：playing 時 >15 就停（防抖靠 STOP_DEBOUNCE_MS）
#define STOP_DEBOUNCE_MS        2000  // 掉出範圍後維持多久才真的靜音
                                      // ★ 2026-08-28 實車：XCMG 停車/低速時車速在 0↔1 之間
                                      //   每 50~200ms 抖一次，500ms 擋不住 → 播放/靜音狂切換，
                                      //   每次 → 播放 都讓喇叭從頭重播，聲音行為變得不可預測。
                                      //   拉到 2000ms：抖動期間維持播放（車確實在動），
                                      //   真的停穩 2 秒才靜音。

// 靜音指令重送間隔（ms）。
// ★ 2026-08-28 實車問題：停止指令只送一次，該幀遺失就永遠停不下來。
//   播放不可重送（S24FS 循環模式下會從頭重播＝爆音），
//   但「停止」是冪等的，重送無害 → 只對靜音做週期重送。
#define STOP_REPEAT_MS          300

// ===== 播放閉迴路（2026-09-06 辦公室桌測：ramp 整段沒聲音）=====
// 播放幀只送一次，喇叭若漏接就整段靜音。加入：
//   1) 播放幀送出後若沒收到喇叭回覆(01 52)，隔 AW_PLAY_RETRY_MS 再送，最多 AW_PLAY_RETRY_MAX 次
//      （剛起播 <1s 內重送，從頭重播幾乎聽不出來；有回覆就不重送 → 無爆音）
//   2) 播放中每 AW_PLAY_VERIFY_MS 用查詢幀(01 53)問一次狀態，喇叭回「停止」才補送播放
//      （查詢不會重播；喇叭不回覆就不動作，不會亂重送）
#define AW_PLAY_RETRY_MAX       2
#define AW_PLAY_RETRY_MS        250
#define AW_PLAY_VERIFY_MS       1000
                                      // 車速=0 持續此時間才算「真的停車」(用來判斷換首)

// 單一音檔：固定播 AW001（客戶只要一個聲音,不輪播）
#define AW_TRACK                1

// 音量 0~31（實測上限 31）：目前用 28；上車現場再調 辦公室用5
#define AW_VOLUME               22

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
