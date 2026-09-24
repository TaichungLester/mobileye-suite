/**
 * Task 3: AW-S24FS-P 喇叭 RS485 Writer（取代 v2 的 buzzer_writer）
 *
 * - ESP32 UART2 → SP3485EN(隔離) → AW-S24FS-P 喇叭(白A/蓝B)
 * - S24FS 出廠預設「自訂協議」(XOR 校驗)，9600 8N1
 * - 播放幀(7 byte)：01 51 <folder> 00 <volume> <XOR> 02   喇叭回 01 52 ...
 * - 查詢幀(7 byte)：01 53 00 00 00 <XOR> 02                喇叭回 01 54 00 00 <0停/1播> XOR 02
 *     folder : 0=停止, 1=AW001 ... 10=AW010
 *     volume : 0~28(0x1C)
 *     XOR    : 前 5 byte 互斥或
 * - 方向控制：發送前拉高 DE、送完拉低（本板 SP3485EN 非自動方向，DE 真的生效）
 *
 * 注意：S24FS 在「循環播放」模式下，收到一次 play 就會持續 loop，
 *       重送同一首會把音檔從頭重播(爆音)，所以播放幀只在：
 *         a) 切換到播放時送一次
 *         b) 該幀沒收到喇叭回覆時，短間隔內補送(最多 AW_PLAY_RETRY_MAX 次)
 *         c) 播放中定期查詢(01 53)喇叭回「停止」時補送
 *       停止幀是冪等的，由 avas_logic 週期重送。
 *
 * 2026-09-06 桌測發現：播放幀在 dongle 端 100% 收到且 XOR 正確，但喇叭偶爾整段
 *   不播且從不回覆 → 單靠「送一次」不夠，改為上面的閉迴路。
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "driver/uart.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"

#include "config.h"
#include "aw_writer_rs485.h"

#define AW_UART_PORT  UART_NUM_2

static const char *TAG = "AW_RS485";

/* 送 7-byte 幀（含 DE 方向控制），然後讀喇叭回覆最多 80ms。
 * 回傳讀到的 byte 數（0 = 無回覆），回覆內容放在 rx。 */
static int aw_xfer(const uint8_t *f, uint8_t *rx, int rx_max)
{
    uart_flush_input(AW_UART_PORT);                 // 清掉舊資料，避免讀到上一次的回覆
    gpio_set_level(AW_RS485_DE_GPIO, 1);            // 發送
    esp_rom_delay_us(50);
    uart_write_bytes(AW_UART_PORT, (const char *)f, 7);
    uart_wait_tx_done(AW_UART_PORT, pdMS_TO_TICKS(50));
    esp_rom_delay_us(100);                          // 等最後一個 bit 送完
    gpio_set_level(AW_RS485_DE_GPIO, 0);            // 回接收

    // S24FS 回 7 byte，等到 7 byte 就返回，最多 80ms
    int n = uart_read_bytes(AW_UART_PORT, rx, 7, pdMS_TO_TICKS(80));
    if (n == 7 && rx_max > 7) {
        // 多讀一下，確認後面沒有殘留（診斷用）
        n += uart_read_bytes(AW_UART_PORT, rx + 7, rx_max - 7, pdMS_TO_TICKS(5));
    }
    return n < 0 ? 0 : n;
}

static void build_frame(uint8_t *f, uint8_t fn, uint8_t d1, uint8_t d2)
{
    f[0] = 0x01; f[1] = fn; f[2] = d1; f[3] = 0x00; f[4] = d2;
    f[5] = f[0] ^ f[1] ^ f[2] ^ f[3] ^ f[4];
    f[6] = 0x02;
}

static void log_hex(char *out, const uint8_t *b, int n)
{
    int q = 0;
    for (int i = 0; i < n && i < 16; i++) q += sprintf(out + q, "%02X ", b[i]);
    out[q] = 0;
}

/* 自訂協議：播放 folder（0=停）並設定 volume。回傳 true = 喇叭有正確回覆(01 52) */
static bool aw_send(uint8_t folder, uint8_t volume)
{
    uint8_t f[7], rx[16];
    build_frame(f, 0x51, folder, volume);
    int n = aw_xfer(f, rx, sizeof(rx));
    bool ok = (n >= 2 && rx[0] == 0x01 && rx[1] == 0x52);
    if (n > 0) {
        char hex[3 * 16 + 1]; log_hex(hex, rx, n);
        ESP_LOGI(TAG, "送出 %02X %02X %02X %02X %02X %02X %02X → 喇叭回覆(%d): %s%s",
                 f[0], f[1], f[2], f[3], f[4], f[5], f[6], n, hex, ok ? "✅" : "❓格式不符");
    } else {
        ESP_LOGW(TAG, "⚠ 送出 folder=%u vol=%u 但喇叭無回覆 —— 指令可能沒送達",
                 folder, volume);
    }
    return ok;
}

/* 查詢播放狀態。回傳 1=正在播放, 0=停止, -1=無回覆/格式不符 */
static int aw_query_status(void)
{
    uint8_t f[7], rx[16];
    build_frame(f, 0x53, 0, 0);
    int n = aw_xfer(f, rx, sizeof(rx));
    if (n >= 7 && rx[0] == 0x01 && rx[1] == 0x54 &&
        rx[5] == (rx[0] ^ rx[1] ^ rx[2] ^ rx[3] ^ rx[4])) {
        return rx[4] ? 1 : 0;
    }
    if (n > 0) {
        char hex[3 * 16 + 1]; log_hex(hex, rx, n);
        ESP_LOGW(TAG, "查詢狀態回覆格式不符(%d): %s", n, hex);
    }
    return -1;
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
    ESP_LOGI(TAG, "AW RS485 就緒：UART2 TX%d/RX%d DE%d, 9600 8N1（自訂協議，播放閉迴路：重送%d次/%dms，查狀態每%dms）",
             AW_UART_TX_GPIO, AW_UART_RX_GPIO, AW_RS485_DE_GPIO,
             AW_PLAY_RETRY_MAX, AW_PLAY_RETRY_MS, AW_PLAY_VERIFY_MS);

    avas_cmd_t cmd;
    avas_cmd_t last = { .audio_id = 0xFF, .volume = 0xFF };

    // 閉迴路狀態
    bool    play_acked   = true;   // 目前這首播放幀是否已收到喇叭回覆
    int     play_retries = 0;      // 已補送次數
    int64_t next_action_us = 0;    // 下一次補送 / 查詢的時間
    int64_t now;

    while (1) {
        // 等待新命令；播放中則只等到下一個補送/查詢時間點
        TickType_t wait = pdMS_TO_TICKS(200);
        if (last.audio_id != 0 && last.audio_id != 0xFF) {
            now = esp_timer_get_time();
            int64_t dt_ms = (next_action_us - now) / 1000;
            if (dt_ms < 1) dt_ms = 1;
            if (dt_ms < 200) wait = pdMS_TO_TICKS(dt_ms);
        }

        if (xQueueReceive(cmd_queue, &cmd, wait) == pdPASS) {
            bool ok = aw_send(cmd.audio_id, cmd.volume);
            now = esp_timer_get_time();

            if (cmd.audio_id != last.audio_id || cmd.volume != last.volume) {
                if (cmd.audio_id == 0)
                    ESP_LOGI(TAG, "→ 靜音");
                else
                    ESP_LOGI(TAG, "→ 播 AW%03d vol=%d", cmd.audio_id, cmd.volume);
            }
            last = cmd;

            if (cmd.audio_id != 0) {
                play_acked   = ok;
                play_retries = 0;
                next_action_us = now + (ok ? AW_PLAY_VERIFY_MS : AW_PLAY_RETRY_MS) * 1000LL;
            }
            continue;
        }

        // 沒有新命令：播放中的閉迴路
        if (last.audio_id == 0 || last.audio_id == 0xFF) continue;
        now = esp_timer_get_time();
        if (now < next_action_us) continue;

        if (!play_acked && play_retries < AW_PLAY_RETRY_MAX) {
            // 播放幀沒被確認 → 補送
            play_retries++;
            ESP_LOGW(TAG, "播放幀未獲回覆，補送第 %d 次", play_retries);
            play_acked = aw_send(last.audio_id, last.volume);
            now = esp_timer_get_time();
            next_action_us = now + (play_acked ? AW_PLAY_VERIFY_MS : AW_PLAY_RETRY_MS) * 1000LL;
        } else {
            // 定期查詢：喇叭說「停止」才補送播放（查詢本身不會重播）
            int st = aw_query_status();
            now = esp_timer_get_time();
            if (st == 0) {
                ESP_LOGW(TAG, "喇叭回報「停止」但應在播放 → 補送播放 AW%03d", last.audio_id);
                play_acked = aw_send(last.audio_id, last.volume);
                now = esp_timer_get_time();
                play_retries = 0;
            } else if (st == 1) {
                ESP_LOGD(TAG, "狀態查詢：播放中 ✅");
                play_acked = true;
            }
            next_action_us = now + AW_PLAY_VERIFY_MS * 1000LL;
        }
    }
}
