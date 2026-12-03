#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "adas_types.h"
#include "at35_formatter.h"
#include "ble_transfer.h"
#include "board_io.h"
#include "config_store.h"
#include "decoder_selftest.h"
#include "event_log.h"
#include "mobileye_decoder.h"
#include "raw_can_ring.h"
#include "rtc_pcf85063.h"
#include "rule_engine.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"

#define CAN_TX_GPIO 15
#define CAN_RX_GPIO 16
static const char *TAG = "mobileye_decoder";
static QueueHandle_t s_can_rx_queue;

typedef struct {
    uint32_t id;
    uint8_t dlc;
    uint8_t data[8];
} can_rx_item_t;

static void print_event(const rule_event_t *event, void *ctx)
{
    (void)ctx;
    event_log_transition(event);
    if (!event->active) return;
    char line[96];
    int n = at35_format_event(event, line, sizeof(line));
    if (n > 0) {
        ESP_LOGI(TAG, "AT35 %.*s", n >= 2 ? n - 2 : n, line);
        board_write_outputs(line, (size_t)n);
        ble_transfer_publish_live(line, (size_t)n);
    }
}

static bool IRAM_ATTR can_rx_done(twai_node_handle_t node,
                                  const twai_rx_done_event_data_t *event,
                                  void *user_ctx)
{
    (void)event;
    (void)user_ctx;
    uint8_t buffer[TWAI_FRAME_MAX_LEN];
    twai_frame_t rx = {
        .buffer = buffer,
        .buffer_len = sizeof(buffer),
    };
    BaseType_t task_woken = pdFALSE;

    if (twai_node_receive_from_isr(node, &rx) == ESP_OK &&
        !rx.header.ide && !rx.header.rtr && rx.header.dlc >= 8) {
        can_rx_item_t item = {
            .id = rx.header.id,
            .dlc = rx.header.dlc,
        };
        memcpy(item.data, buffer, sizeof(item.data));
        xQueueSendFromISR(s_can_rx_queue, &item, &task_woken);
    }
    return task_woken == pdTRUE;
}

static void can_init(void)
{
    s_can_rx_queue = xQueueCreate(64, sizeof(can_rx_item_t));
    assert(s_can_rx_queue != NULL);

    twai_onchip_node_config_t config = {
        .io_cfg = {
            .tx = CAN_TX_GPIO,
            .rx = CAN_RX_GPIO,
            .quanta_clk_out = -1,
            .bus_off_indicator = -1,
        },
        .bit_timing.bitrate = 500000,
        // ESP-IDF 5.5 requires at least one slot even though this application
        // only receives Mobileye frames.
        .tx_queue_depth = 1,
    };
    twai_node_handle_t node;
    ESP_ERROR_CHECK(twai_new_node_onchip(&config, &node));

    const twai_event_callbacks_t callbacks = {
        .on_rx_done = can_rx_done,
    };
    ESP_ERROR_CHECK(twai_node_register_event_callbacks(node, &callbacks, NULL));
    ESP_ERROR_CHECK(twai_node_enable(node));
}

void app_main(void)
{
    decoder_selftest_run();
    app_config_t app_config;
    ESP_ERROR_CHECK(config_store_init());
    ESP_ERROR_CHECK(config_store_load(&app_config));
    ESP_ERROR_CHECK(raw_can_ring_init(1024));
    ESP_ERROR_CHECK(board_io_init(&app_config));

    setenv("TZ", "CST-8", 1);
    tzset();
    esp_err_t rtc_err = rtc_pcf85063_init();
    if (rtc_err == ESP_OK) {
        rtc_err = rtc_pcf85063_sync_system();
        if (rtc_err != ESP_OK) ESP_LOGW(TAG, "RTC has no valid time yet; set it from the app");
    } else {
        ESP_LOGW(TAG, "RTC unavailable: %s", esp_err_to_name(rtc_err));
    }

    ESP_ERROR_CHECK(event_log_init(app_config.vehicle_id, app_config.retention_days));
    ESP_ERROR_CHECK(ble_transfer_init(&app_config));
    can_init();
    mobileye_state_t state = {0};
    rule_engine_t rules;
    rule_engine_init(&rules, app_config.profile);
    ESP_LOGI(TAG, "Ready: CAN 500 kbps + BLE Mobileye-Interpreter, profile=%s",
             app_config.profile == RULE_PROFILE_V1 ? "V1" : "V3.7a");

    while (true) {
        can_rx_item_t rx;
        if (xQueueReceive(s_can_rx_queue, &rx, portMAX_DELAY) != pdTRUE) continue;
        mobileye_can_frame_t frame = {
            .id = rx.id,
            .dlc = rx.dlc,
            .timestamp_ms = (uint64_t)(esp_timer_get_time() / 1000),
        };
        memcpy(frame.data, rx.data, 8);
        mobileye_changes_t changes;
        if (!mobileye_decode(&frame, &state, &changes)) continue;
        raw_can_ring_push(&frame);
        ESP_LOGD(TAG, "CAN %03" PRIX32 " %02X %02X %02X %02X %02X %02X %02X %02X",
                 frame.id, frame.data[0], frame.data[1], frame.data[2], frame.data[3],
                 frame.data[4], frame.data[5], frame.data[6], frame.data[7]);
        rule_engine_process(&rules, &state, &changes, frame.timestamp_ms, print_event, NULL);
    }
}
