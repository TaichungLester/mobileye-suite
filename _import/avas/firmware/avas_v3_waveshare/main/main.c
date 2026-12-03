/**
 * AVAS 行人警示系統 - ESP32-S3 韌體 V3
 *
 * 適用：徐工 XPT75E3 偏頭式電動牽引車
 * 架構：
 *   - 車輛 CAN (TWAI 內建)：listen-only, 250kbps, 29-bit J1939（讀車速 0x18FEBF0B）
 *   - AW-S24FS-P 喇叭：ESP32 UART2 → MAX3485/MAX13487 → 喇叭(RS485, 自訂協議 9600 8N1)
 *   - 10 首音檔 AW001~AW010 輪播，每次停車再起步換下一首
 *   - 播放範圍 1~10 km/h，停車與 >10 靜音
 *
 * 日期：2026-06-24　版本：V3.0
 */

#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "nvs_flash.h"

#include "config.h"
#include "can_reader.h"
#include "avas_logic.h"
#include "aw_writer_rs485.h"

static const char *TAG = "AVAS_MAIN";

// ===== 全域 Queue =====
QueueHandle_t speed_queue = NULL;   // CAN reader → AVAS logic
QueueHandle_t cmd_queue = NULL;     // AVAS logic → AW RS485 writer

void app_main(void)
{
    ESP_LOGI(TAG, "===== AVAS 系統啟動 (V3 喇叭RS485版) =====");
    ESP_LOGI(TAG, "韌體版本: %s", FIRMWARE_VERSION);

    // 1. 初始化 NVS
    esp_err_t ret = nvs_flash_init();
    if (ret == ESP_ERR_NVS_NO_FREE_PAGES || ret == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        ret = nvs_flash_init();
    }
    ESP_ERROR_CHECK(ret);

    // 2. 建立 queue
    speed_queue = xQueueCreate(1, sizeof(uint8_t));     // 車速 km/h（mailbox）
    cmd_queue = xQueueCreate(10, sizeof(avas_cmd_t));   // 喇叭命令
    if (!speed_queue || !cmd_queue) {
        ESP_LOGE(TAG, "Queue 建立失敗，系統停止");
        return;
    }

    // 3. 啟動三個 task
    xTaskCreate(can_reader_task, "can_reader", 4096, NULL, 10, NULL);
    xTaskCreate(avas_logic_task, "avas_logic", 4096, NULL, 8, NULL);
    xTaskCreate(aw_writer_task,  "aw_writer",  4096, NULL, 9, NULL);

    ESP_LOGI(TAG, "===== 三個 Task 已啟動，系統正常運行 =====");
}
