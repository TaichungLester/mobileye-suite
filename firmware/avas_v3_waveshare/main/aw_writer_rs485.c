/**
 * Task 3: AW-S24FS-P 喇叭 RS485 Writer（取代 v2 的 buzzer_writer）
 *
 * - ESP32 UART2 → MAX3485/MAX13487 → AW-S24FS-P 喇叭(白A/蓝B)
 * - S24FS 出廠預設「自訂協議」(XOR 校驗)，9600 8N1
 * - 播放幀(7 byte)：01 51 <folder> 00 <volume> <XOR> 02
 *     folder : 0=停止, 1=AW001 ... 10=AW010
 *     volume : 0~28(0x1C)
 *     XOR    : 前 5 byte 互斥或
 * - 方向控制：發送前拉高 DE、送完拉低（自動流向模組可不接 DE，拉著也無害）
 *
 * 注意：S24FS 在「循環播放」模式下，收到一次 play 就會持續 loop，
 *       所以「同一首」只在切換時送一次，不重送（重送會把音檔從頭重播=爆音）。
 *       本 task 只在收到新命令(avas_logic 已做去重)時送，不加心跳重送 play。
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"

#include "config.h"
#include "aw_writer_rs485.h"

#define AW_UART_PORT  UART_NUM_2

static const char *TAG = "AW_RS485";

/* 自訂協議：播放 folder（0=停）並設定 volume，含 DE 方向控制 */
static void aw_send(uint8_t folder, uint8_t volume)
{
    uint8_t f[7];
    f[0] = 0x01;
    f[1] = 0x51;
    f[2] = folder;
    f[3] = 0x00;
    f[4] = volume;
    f[5] = f[0] ^ f[1] ^ f[2] ^ f[3] ^ f[4];
    f[6] = 0x02;

    uart_flush_input(AW_UART_PORT);                 // 清掉舊資料，避免讀到上一次的回覆
    gpio_set_level(AW_RS485_DE_GPIO, 1);            // 發送
    esp_rom_delay_us(50);
    uart_write_bytes(AW_UART_PORT, (const char *)f, 7);
    uart_wait_tx_done(AW_UART_PORT, pdMS_TO_TICKS(50));
    esp_rom_delay_us(100);                          // 等最後一個 bit 送完
    gpio_set_level(AW_RS485_DE_GPIO, 0);            // 回接收

    // ---- 讀喇叭回覆（診斷）----
    // S24FS 收到 01 51.. 會回 01 52..（2026-06-23 CH340 實測確認）
    // 本板 RS485 RX(GPIO18) 有接且為隔離 3.3V，可直接驗證指令是否真的送達
    uint8_t rx[16];
    int n = uart_read_bytes(AW_UART_PORT, rx, sizeof(rx), pdMS_TO_TICKS(80));
    if (n > 0) {
        char hex[3 * 16 + 1]; int q = 0;
        for (int i = 0; i < n && i < 16; i++) q += sprintf(hex + q, "%02X ", rx[i]);
        bool ok = (n >= 2 && rx[0] == 0x01 && rx[1] == 0x52);
        ESP_LOGI(TAG, "送出 %02X %02X %02X %02X %02X %02X %02X → 喇叭回覆(%d): %s%s",
                 f[0], f[1], f[2], f[3], f[4], f[5], f[6], n, hex, ok ? "✅" : "❓格式不符");
    } else {
        ESP_LOGW(TAG, "⚠ 送出 folder=%u vol=%u 但喇叭無回覆 —— 指令可能沒送達",
                 folder, volume);
    }
}

static esp_err_t init_rs485(void)
{
    const uart_config_t cfg = {
        .baud_rate  = AW_UART_BAUD,
        .data_bits  = UART_DATA_8_BITS,
        .parity     = UART_PARITY_DISABLE,
        .stop_bits  = UART_STOP_BITS_1,
        .flow_ctrl  = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };
    esp_err_t r;
    if ((r = uart_driver_install(AW_UART_PORT, 256, 256, 0, NULL, 0)) != ESP_OK) return r;
    if ((r = uart_param_config(AW_UART_PORT, &cfg)) != ESP_OK) return r;
    if ((r = uart_set_pin(AW_UART_PORT, AW_UART_TX_GPIO, AW_UART_RX_GPIO,
                          UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE)) != ESP_OK) return r;

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << AW_RS485_DE_GPIO,
        .mode = GPIO_MODE_OUTPUT,
    };
    gpio_config(&io);
    gpio_set_level(AW_RS485_DE_GPIO, 0);            // 預設接收
    return ESP_OK;
}

void aw_writer_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task 啟動");

    if (init_rs485() != ESP_OK) {
        ESP_LOGE(TAG, "RS485 初始化失敗，task 維持靜止");
        while (1) vTaskDelay(pdMS_TO_TICKS(1000));
    }

    aw_send(0, AW_VOLUME);   // 開機先送停止（fail-safe 靜音）
    ESP_LOGI(TAG, "AW RS485 就緒：UART2 TX%d/RX%d DE%d, 9600 8N1（自訂協議）",
             AW_UART_TX_GPIO, AW_UART_RX_GPIO, AW_RS485_DE_GPIO);

    avas_cmd_t cmd;
    avas_cmd_t last = { .audio_id = 0xFF, .volume = 0xFF };

    while (1) {
        if (xQueueReceive(cmd_queue, &cmd, pdMS_TO_TICKS(200)) == pdPASS) {
            aw_send(cmd.audio_id, cmd.volume);

            if (cmd.audio_id != last.audio_id || cmd.volume != last.volume) {
                if (cmd.audio_id == 0)
                    ESP_LOGI(TAG, "→ 靜音");
                else
                    ESP_LOGI(TAG, "→ 播 AW%03d vol=%d", cmd.audio_id, cmd.volume);
                last = cmd;
            }
        }
    }
}
