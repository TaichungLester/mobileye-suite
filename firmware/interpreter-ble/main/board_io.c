#include "board_io.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"

#define RS485_TX_GPIO 17
#define RS485_RX_GPIO 18
#define RS485_RTS_GPIO 21
#define RS232_TX_GPIO 2
#define ALERT_630_GPIO 1

static app_config_t s_config;
static const char *TAG = "board_io";

esp_err_t board_io_init(const app_config_t *config)
{
    if (!config) return ESP_ERR_INVALID_ARG;
    s_config = *config;
    gpio_config_t alert = {
        .pin_bit_mask = 1ULL << ALERT_630_GPIO,
        .mode = GPIO_MODE_OUTPUT_OD,
        .pull_up_en = GPIO_PULLUP_ENABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&alert));
    gpio_set_level(ALERT_630_GPIO, 1);

    uart_config_t u = {.baud_rate = (int)config->serial_baud, .data_bits = UART_DATA_8_BITS,
                       .parity = UART_PARITY_DISABLE, .stop_bits = UART_STOP_BITS_1,
                       .flow_ctrl = UART_HW_FLOWCTRL_DISABLE, .source_clk = UART_SCLK_DEFAULT};
    if (config->rs485_enabled) {
        ESP_ERROR_CHECK(uart_driver_install(UART_NUM_1, 1024, 1024, 0, NULL, 0));
        ESP_ERROR_CHECK(uart_param_config(UART_NUM_1, &u));
        ESP_ERROR_CHECK(uart_set_pin(UART_NUM_1, RS485_TX_GPIO, RS485_RX_GPIO,
                                     RS485_RTS_GPIO, UART_PIN_NO_CHANGE));
        ESP_ERROR_CHECK(uart_set_mode(UART_NUM_1, UART_MODE_RS485_HALF_DUPLEX));
    }
    ESP_ERROR_CHECK(uart_driver_install(UART_NUM_2, 1024, 1024, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(UART_NUM_2, &u));
    ESP_ERROR_CHECK(uart_set_pin(UART_NUM_2, RS232_TX_GPIO, UART_PIN_NO_CHANGE,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
    ESP_LOGI(TAG, "RS232 ready: UART2 TX=GPIO%d baud=%lu 8N1",
             RS232_TX_GPIO, (unsigned long)config->serial_baud);
    return ESP_OK;
}

void board_write_outputs(const char *data, size_t length)
{
    if (s_config.rs485_enabled) uart_write_bytes(UART_NUM_1, data, length);
    int written = uart_write_bytes(UART_NUM_2, data, length);
    esp_err_t done = uart_wait_tx_done(UART_NUM_2, pdMS_TO_TICKS(100));
    ESP_LOGI(TAG, "RS232 TX requested=%u written=%d done=%s",
             (unsigned)length, written, esp_err_to_name(done));
}

void board_set_630_alert(bool active)
{
    gpio_set_level(ALERT_630_GPIO, active ? 0 : 1);
}
