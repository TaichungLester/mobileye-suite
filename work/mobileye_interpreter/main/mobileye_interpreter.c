#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "driver/twai.h"
#include "esp_check.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#define MOBILEYE_CAN_TX_GPIO GPIO_NUM_4
#define MOBILEYE_CAN_RX_GPIO GPIO_NUM_5
#define MOBILEYE_OUTPUT_PERIOD_MS 500

static const char *TAG = "mobileye";

typedef struct {
    uint32_t id;
    uint8_t dlc;
    uint8_t data[TWAI_FRAME_MAX_DLC];
    TickType_t received_at;
    bool valid;
} cached_can_frame_t;

static cached_can_frame_t s_frames[] = {
    {.id = 0x700},
    {.id = 0x760},
    {.id = 0x610},
    {.id = 0x620},
    {.id = 0x630},
};

static cached_can_frame_t *find_cache(uint32_t id)
{
    for (size_t i = 0; i < sizeof(s_frames) / sizeof(s_frames[0]); ++i) {
        if (s_frames[i].id == id) {
            return &s_frames[i];
        }
    }
    return NULL;
}

static void cache_message(const twai_message_t *message)
{
    if (message->extd || message->rtr) {
        return;
    }

    cached_can_frame_t *frame = find_cache(message->identifier);
    if (frame == NULL) {
        return;
    }

    frame->dlc = message->data_length_code;
    memcpy(frame->data, message->data, frame->dlc);
    frame->received_at = xTaskGetTickCount();
    frame->valid = true;
}

static void log_frame(const cached_can_frame_t *frame)
{
    if (!frame->valid) {
        ESP_LOGI(TAG, "%03" PRIX32 ": --", frame->id);
        return;
    }

    char text[3 * TWAI_FRAME_MAX_DLC + 1] = {0};
    size_t offset = 0;
    for (uint8_t i = 0; i < frame->dlc; ++i) {
        offset += snprintf(text + offset, sizeof(text) - offset, "%02X ", frame->data[i]);
    }

    ESP_LOGI(TAG, "%03" PRIX32 " [%u]: %s", frame->id, frame->dlc, text);
}

static void output_snapshot(void)
{
    /*
     * Initial bring-up output:
     * - 0x700 and 0x760 are treated as a pair.
     * - 0x610, 0x620 and 0x630 are independent.
     * Protocol translation and BLE notification will replace these logs.
     */
    ESP_LOGI(TAG, "----- 500 ms snapshot -----");

    if (s_frames[0].valid && s_frames[1].valid) {
        log_frame(&s_frames[0]);
        log_frame(&s_frames[1]);
    } else {
        ESP_LOGI(TAG, "700/760 pair not complete");
    }

    log_frame(&s_frames[2]);
    log_frame(&s_frames[3]);
    log_frame(&s_frames[4]);
}

static esp_err_t start_twai(void)
{
    const twai_general_config_t general_config =
        TWAI_GENERAL_CONFIG_DEFAULT(
            MOBILEYE_CAN_TX_GPIO,
            MOBILEYE_CAN_RX_GPIO,
            TWAI_MODE_LISTEN_ONLY);

    const twai_timing_config_t timing_config = TWAI_TIMING_CONFIG_500KBITS();
    const twai_filter_config_t filter_config = TWAI_FILTER_CONFIG_ACCEPT_ALL();

    ESP_RETURN_ON_ERROR(
        twai_driver_install(&general_config, &timing_config, &filter_config),
        TAG,
        "TWAI driver installation failed");

    ESP_RETURN_ON_ERROR(twai_start(), TAG, "TWAI start failed");
    ESP_LOGI(
        TAG,
        "TWAI listen-only started: 500 kbit/s, RX=GPIO%d",
        MOBILEYE_CAN_RX_GPIO);
    return ESP_OK;
}

void app_main(void)
{
    ESP_ERROR_CHECK(start_twai());

    TickType_t last_output = xTaskGetTickCount();
    const TickType_t output_period = pdMS_TO_TICKS(MOBILEYE_OUTPUT_PERIOD_MS);

    while (true) {
        twai_message_t message;
        if (twai_receive(&message, pdMS_TO_TICKS(50)) == ESP_OK) {
            cache_message(&message);
        }

        const TickType_t now = xTaskGetTickCount();
        if ((now - last_output) >= output_period) {
            last_output += output_period;
            output_snapshot();
        }
    }
}
