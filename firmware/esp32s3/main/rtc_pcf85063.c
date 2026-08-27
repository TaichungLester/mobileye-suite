#include "rtc_pcf85063.h"
#include <sys/time.h>
#include "driver/i2c_master.h"
#include "esp_check.h"

#define RTC_ADDR 0x51
#define RTC_SCL_GPIO 38
#define RTC_SDA_GPIO 39

static i2c_master_bus_handle_t s_bus;
static i2c_master_dev_handle_t s_dev;

static uint8_t bcd_to_dec(uint8_t value) { return (value >> 4) * 10 + (value & 0x0f); }
static uint8_t dec_to_bcd(int value) { return (uint8_t)(((value / 10) << 4) | (value % 10)); }

esp_err_t rtc_pcf85063_init(void)
{
    i2c_master_bus_config_t bus_cfg = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = RTC_SDA_GPIO,
        .scl_io_num = RTC_SCL_GPIO,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus_cfg, &s_bus));
    i2c_device_config_t dev_cfg = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = RTC_ADDR,
        .scl_speed_hz = 100000,
    };
    return i2c_master_bus_add_device(s_bus, &dev_cfg, &s_dev);
}

esp_err_t rtc_pcf85063_get(struct tm *t, bool *valid)
{
    if (!t || !valid) return ESP_ERR_INVALID_ARG;
    uint8_t reg = 0x04, d[7];
    esp_err_t err = i2c_master_transmit_receive(s_dev, &reg, 1, d, sizeof(d), 100);
    if (err != ESP_OK) return err;
    *valid = (d[0] & 0x80) == 0;
    *t = (struct tm){0};
    t->tm_sec = bcd_to_dec(d[0] & 0x7f);
    t->tm_min = bcd_to_dec(d[1] & 0x7f);
    t->tm_hour = bcd_to_dec(d[2] & 0x3f);
    t->tm_mday = bcd_to_dec(d[3] & 0x3f);
    t->tm_wday = bcd_to_dec(d[4] & 0x07);
    t->tm_mon = bcd_to_dec(d[5] & 0x1f) - 1;
    t->tm_year = bcd_to_dec(d[6]) + 100;
    t->tm_isdst = 0;
    return ESP_OK;
}

esp_err_t rtc_pcf85063_set(const struct tm *t)
{
    if (!t) return ESP_ERR_INVALID_ARG;
    uint8_t d[] = {0x04, dec_to_bcd(t->tm_sec), dec_to_bcd(t->tm_min),
                   dec_to_bcd(t->tm_hour), dec_to_bcd(t->tm_mday),
                   dec_to_bcd(t->tm_wday), dec_to_bcd(t->tm_mon + 1),
                   dec_to_bcd((t->tm_year + 1900) % 100)};
    return i2c_master_transmit(s_dev, d, sizeof(d), 100);
}

esp_err_t rtc_pcf85063_sync_system(void)
{
    struct tm t;
    bool valid;
    ESP_RETURN_ON_ERROR(rtc_pcf85063_get(&t, &valid), "rtc", "RTC read failed");
    if (!valid) return ESP_ERR_INVALID_STATE;
    time_t sec = mktime(&t);
    struct timeval tv = {.tv_sec = sec};
    return settimeofday(&tv, NULL) == 0 ? ESP_OK : ESP_FAIL;
}
