#pragma once
#include "adas_types.h"
#include "esp_err.h"

typedef struct {
    char vehicle_id[24];
    rule_profile_t profile;
    uint32_t serial_baud;
    uint16_t retention_days;
    bool rs485_enabled;
    bool rs232_enabled;
    uint32_t ble_pin;
} app_config_t;

esp_err_t config_store_init(void);
esp_err_t config_store_load(app_config_t *config);
esp_err_t config_store_set_vehicle(const char *vehicle_id);
esp_err_t config_store_set_profile(rule_profile_t profile);
