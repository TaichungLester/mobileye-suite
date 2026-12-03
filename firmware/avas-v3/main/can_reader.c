/**
 * Task 1: 車輛 CAN Reader
 *
 * - 使用 ESP32-S3 內建 TWAI 控制器
 * - Listen-Only 模式（硬體層級禁止發送，絕對安全）
 * - 250kbps，29-bit 擴展幀
 * - 過濾出 0x186 訊息，解析 byte5 為車速 km/h
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "driver/twai.h"

#include "config.h"
#include "can_reader.h"

static const char *TAG = "CAN_READER";

// ★ Debug 開關 ★
// 0 = LISTEN_ONLY 模式（正式版必須 0，不污染車輛 CAN bus）
// 1 = NORMAL 模式（桌面測試用，ESP32 會 ACK 收到的 frame，
//                  避免 USBCAN 因無人 ACK 進 bus-off）
// 量產前一定要改回 0！
#define VEHICLE_CAN_DEBUG_NORMAL_MODE   1   // ★ 車測/量產=0(listen-only,不干擾車輛CAN)；辦公室模擬器才改 1 ★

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
    twai_timing_config_t t_config = TWAI_TIMING_CONFIG_250KBITS();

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
    ESP_LOGI(TAG, "車輛 CAN 已啟動：NORMAL 模式（debug）, 250kbps");
#else
    ESP_LOGI(TAG, "車輛 CAN 已啟動：listen-only, 250kbps");
#endif

    // ===== 主迴圈 =====
    twai_message_t msg;
    while (1) {
        // 阻塞等待 CAN frame，最多等 1 秒
        esp_err_t result = twai_receive(&msg, pdMS_TO_TICKS(1000));

        if (result == ESP_OK) {
            // 收到 frame，檢查 ID + 必須是 29-bit 擴展幀（J1939 PGN 65215）
            if (msg.identifier == VEHICLE_SPEED_CAN_ID && msg.extd) {
                if (msg.data_length_code >= 2) {
                    // J1939 WSI 車速編碼：bytes 0-1 LE 16-bit / 256 = km/h
                    uint16_t raw = msg.data[0] | (msg.data[1] << 8);
                    uint16_t speed_calc = raw >> 8;

                    // 簡單合理性檢查：> 100 km/h 視為錯誤訊號
                    if (speed_calc <= 100) {
                        uint8_t speed_kmh = (uint8_t)speed_calc;
                        // 寫入 queue（覆蓋舊值，永遠保留最新）
                        xQueueOverwrite(speed_queue, &speed_kmh);

                        // Debug 模式：速度有變就立刻印，沒變則每 50 筆印一次
                        // 上線後可改回「只 ESP_LOGD」減少 log 量
                        static uint8_t last_logged_speed = 0xFF;
                        static int log_counter = 0;
                        if (speed_kmh != last_logged_speed || ++log_counter >= 50) {
                            ESP_LOGI(TAG, "車速: %d km/h (frame 計數 %d)", speed_kmh, log_counter);
                            last_logged_speed = speed_kmh;
                            log_counter = 0;
                        }
                    } else {
                        ESP_LOGW(TAG, "車速異常: %u km/h (忽略)", speed_calc);
                    }
                }
            }
            // 其他 ID 直接忽略（包括 0x18EFD012、0x18EFD013 等不需要的訊號）
        }
        else if (result == ESP_ERR_TIMEOUT) {
            ESP_LOGW(TAG, "1 秒沒收到任何 CAN frame，可能車輛 CAN 異常");
            // 不寫 queue，watchdog 會處理
        }
    }
}
