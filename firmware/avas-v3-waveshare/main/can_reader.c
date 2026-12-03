/**
 * Task 1: 車輛 CAN Reader
 *
 * - 使用 ESP32-S3 內建 TWAI 控制器
 * - Listen-Only 模式（硬體層級禁止發送，絕對安全）
 * - 250kbps，29-bit 擴展幀
 * - 過濾出 0x186 訊息，解析 byte5 為車速 km/h
 */

#include <stdio.h>
#include <stdbool.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/twai.h"

#include "config.h"
#include "can_reader.h"

static const char *TAG = "CAN_READER";

// ★ Debug 開關 ★
// 0 = LISTEN_ONLY 模式（正式版必須 0，不污染車輛 CAN bus）
// 1 = NORMAL 模式（桌面測試用，ESP32 會 ACK 收到的 frame，
//                  避免 USBCAN 因無人 ACK 進 bus-off）
// 量產前一定要改回 0！
#define VEHICLE_CAN_DEBUG_NORMAL_MODE   0   // ★ 車測/量產=0(listen-only,不干擾車輛CAN)；辦公室模擬器才改 1 ★

// ★ 診斷用：CAN Reader 的輸出鮑率
//   0 = 250kbps（車輛 J1939 匯流排，AVAS 原設計）
//   1 = 500kbps（Mobileye 標準，CAN Reader 輸出很可能是這個）
#define VEHICLE_CAN_USE_500K            0

// ★ 診斷用：1 = 收到新的 CAN ID 就印一次（用來看對方到底吐什麼）
#define VEHICLE_CAN_DUMP_NEW_IDS        1

// 診斷計數器
static volatile uint32_t g_rx_total = 0;   // 每秒收到的總幀數
static volatile uint32_t g_rx_speed = 0;   // 其中符合車速 ID 的幀數
static volatile uint8_t  g_last_data[8];   // 最後一幀車速訊息的原始內容
static volatile uint8_t  g_last_dlc = 0;

void can_reader_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task 啟動");

    // ===== TWAI 設定 =====
#if VEHICLE_CAN_DEBUG_NORMAL_MODE
    ESP_LOGW(TAG, "★ Debug: NORMAL 模式（ESP32 會 ACK，量產前改回 LISTEN_ONLY）");
    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(
        VEHICLE_CAN_TX_GPIO,
        VEHICLE_CAN_RX_GPIO,
        TWAI_MODE_NORMAL
    );
#else
    // ★ 關鍵：TWAI_MODE_LISTEN_ONLY 硬體層級禁止發送
    twai_general_config_t g_config = TWAI_GENERAL_CONFIG_DEFAULT(
        VEHICLE_CAN_TX_GPIO,
        VEHICLE_CAN_RX_GPIO,
        TWAI_MODE_LISTEN_ONLY  // ← 這行是車輛安全的關鍵
    );
#endif
    g_config.rx_queue_len = 20;

    // 250kbps
    #if VEHICLE_CAN_USE_500K
    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_500KBITS();
#else
    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_250KBITS();
#endif

    // 全部接收（不過濾，由軟體判斷 ID）
    twai_filter_config_t f_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    // 安裝驅動
    if (twai_driver_install(&g_config, &t_config, &f_config) != ESP_OK) {
        ESP_LOGE(TAG, "TWAI 驅動安裝失敗");
        vTaskDelete(NULL);
        return;
    }

    if (twai_start() != ESP_OK) {
        ESP_LOGE(TAG, "TWAI 啟動失敗");
        vTaskDelete(NULL);
        return;
    }

#if VEHICLE_CAN_DEBUG_NORMAL_MODE
    ESP_LOGI(TAG, "車輛 CAN 已啟動：NORMAL 模式（debug）, %s", VEHICLE_CAN_USE_500K ? "500kbps" : "250kbps");
#else
    ESP_LOGI(TAG, "車輛 CAN 已啟動：listen-only, %s", VEHICLE_CAN_USE_500K ? "500kbps" : "250kbps");
#endif

    // ===== 主迴圈 =====
    twai_message_t msg;
    while (1) {
        // 阻塞等待 CAN frame，最多等 1 秒
        esp_err_t result = twai_receive(&msg, pdMS_TO_TICKS(1000));

        if (result == ESP_OK) {
            g_rx_total++;

#if VEHICLE_CAN_DUMP_NEW_IDS
            // ===== 診斷：每個第一次出現的 ID 印一次 =====
            {
                #define SEEN_MAX 48
                static uint32_t seen[SEEN_MAX];
                static uint8_t  seen_extd[SEEN_MAX];
                static int      seen_n = 0;
                bool found = false;
                for (int i = 0; i < seen_n; i++)
                    if (seen[i] == msg.identifier && seen_extd[i] == msg.extd) { found = true; break; }
                if (!found && seen_n < SEEN_MAX) {
                    seen[seen_n] = msg.identifier; seen_extd[seen_n] = msg.extd; seen_n++;
                    ESP_LOGI(TAG, "★ 新 ID #%d: 0x%08lX %s dlc=%d  %02X %02X %02X %02X %02X %02X %02X %02X",
                             seen_n, (unsigned long)msg.identifier,
                             msg.extd ? "(29b)" : "(11b)", msg.data_length_code,
                             msg.data[0], msg.data[1], msg.data[2], msg.data[3],
                             msg.data[4], msg.data[5], msg.data[6], msg.data[7]);
                }
            }
#endif
            // ================================================================
            // 驗證模式：同時解兩種來源，一趟涵蓋兩種接法
            //   0x18FEBF0B = CAN Reader 輸出（J1939 標準 WSI，÷256）
            //   0x18EF4AEF = SANY STT4500 車輛匯流排原始幀（×0.1）
            // 實際餵給 AVAS 邏輯的來源由 config.h 的 VEHICLE_MODEL 決定
            // ================================================================
            bool is_src = false;
            uint16_t speed_calc = 0;

            if (msg.extd && msg.identifier == 0x18FEBF0BU && msg.data_length_code >= 2) {
                uint16_t raw = msg.data[0] | (msg.data[1] << 8);
                uint16_t sp  = raw >> 8;                       // ÷256
                static uint16_t last_raw_a = 0xFFFF;
                if (raw != last_raw_a) {
                    last_raw_a = raw;
                    ESP_LOGI(TAG, "[0x18FEBF0B/CANReader] 車速=%u km/h (raw=%u) data=%02X %02X %02X %02X %02X %02X %02X %02X",
                             sp, raw, msg.data[0], msg.data[1], msg.data[2], msg.data[3],
                             msg.data[4], msg.data[5], msg.data[6], msg.data[7]);
                }
                if (VEHICLE_MODEL == 0) { is_src = true; speed_calc = sp; }
            }

            if (msg.extd && msg.identifier == 0x18EF4AEFU && msg.data_length_code >= 4) {
                uint16_t raw = msg.data[2] | (msg.data[3] << 8);
                uint16_t sp  = (uint16_t)((raw + 5) / 10);      // ×0.1，四捨五入
                static uint16_t last_raw_b = 0xFFFF;
                if (raw != last_raw_b) {
                    last_raw_b = raw;
                    uint8_t vstate = (msg.data[0] >> 0) & 0x03;
                    uint8_t runmode= (msg.data[0] >> 2) & 0x03;
                    uint8_t gmode  = (msg.data[0] >> 4) & 0x0F;
                    uint8_t gear   = (msg.data[1] >> 0) & 0x0F;
                    uint8_t brk    = (msg.data[1] >> 4) & 0x01;
                    uint8_t drv    = (msg.data[1] >> 5) & 0x01;
                    const char *gname = gear == 0  ? "N空檔" : gear == 13 ? "R倒檔"
                                      : gear == 14 ? "D檔"   : gear == 15 ? "P檔" : "數字檔";
                    ESP_LOGI(TAG,
                        "[0x18EF4AEF/SANY] 車速=%u.%u km/h (raw=%u) | 狀態=%u(%s) 模式=%u 檔位模式=%u "
                        "| 檔位=%u(%s) 驅動=%u 制動=%u | 油門=%u%% 煞車=%u%%",
                        raw / 10, raw % 10, raw,
                        vstate, vstate == 1 ? "啟動" : vstate == 2 ? "熄火" : "其他",
                        runmode, gmode, gear, gname, drv, brk, msg.data[4], msg.data[5]);
                }
                if (VEHICLE_MODEL == 1) { is_src = true; speed_calc = sp; }
            }

            if (is_src) {
                g_rx_speed++;
                g_last_dlc = msg.data_length_code;
                for (int i = 0; i < 8; i++) g_last_data[i] = msg.data[i];

                if (speed_calc <= 100) {
                    uint8_t speed_kmh = (uint8_t)speed_calc;
                    xQueueOverwrite(speed_queue, &speed_kmh);
                    static uint8_t last_logged_speed = 0xFF;
                    if (speed_kmh != last_logged_speed) {
                        ESP_LOGI(TAG, "→ 餵給 AVAS 邏輯的車速: %d km/h", speed_kmh);
                        last_logged_speed = speed_kmh;
                    }
                } else {
                    ESP_LOGW(TAG, "車速異常: %u km/h (忽略)", speed_calc);
                }
            }
            // 其他 ID 直接忽略（包括 0x18EFD012、0x18EFD013 等不需要的訊號）
        }
        else if (result == ESP_ERR_TIMEOUT) {
            ESP_LOGW(TAG, "1 秒沒收到任何 CAN frame，可能車輛 CAN 異常");
            // 不寫 queue，watchdog 會處理
        }

        // ===== 診斷：每秒印一次 TWAI 狀態（桌測用，上線可移除）=====
        // 判讀：
        //   bus_err 一直往上衝 → 匯流排上「有訊號但對不上」（鮑率/格式/接線）
        //   全部是 0 且 rx=0     → 匯流排上根本沒有資料，指示燈亮只是閒置電位
        //   state=BUS_OFF        → 本機被踢出匯流排（NORMAL 模式下才可能）
        {
            static int64_t last_stat_us = 0;
            int64_t now_us = esp_timer_get_time();
            if (now_us - last_stat_us >= 1000000) {
                last_stat_us = now_us;
                twai_status_info_t st;
                if (twai_get_status_info(&st) == ESP_OK) {
                    const char *sname =
                        st.state == TWAI_STATE_STOPPED    ? "STOPPED"    :
                        st.state == TWAI_STATE_RUNNING    ? "RUNNING"    :
                        st.state == TWAI_STATE_BUS_OFF    ? "BUS_OFF"    :
                        st.state == TWAI_STATE_RECOVERING ? "RECOVERING" : "?";
                    ESP_LOGI(TAG,
                        "RX/s=%lu (車速幀 %lu)  最後一幀 dlc=%d data=%02X %02X %02X %02X %02X %02X %02X %02X",
                        (unsigned long)g_rx_total, (unsigned long)g_rx_speed, g_last_dlc,
                        g_last_data[0], g_last_data[1], g_last_data[2], g_last_data[3],
                        g_last_data[4], g_last_data[5], g_last_data[6], g_last_data[7]);
                    g_rx_total = 0; g_rx_speed = 0;
                    ESP_LOGI(TAG,
                        "TWAI state=%s tx_err=%lu rx_err=%lu bus_err=%lu "
                        "rx_missed=%lu rx_overrun=%lu arb_lost=%lu tx_failed=%lu",
                        sname,
                        (unsigned long)st.tx_error_counter,
                        (unsigned long)st.rx_error_counter,
                        (unsigned long)st.bus_error_count,
                        (unsigned long)st.rx_missed_count,
                        (unsigned long)st.rx_overrun_count,
                        (unsigned long)st.arb_lost_count,
                        (unsigned long)st.tx_failed_count);
                }
            }
        }
    }
}
