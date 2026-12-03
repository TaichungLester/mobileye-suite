#include "config_store.h"
#include <string.h>
#include "nvs.h"
#include "nvs_flash.h"
#include "esp_check.h"

#define NS "adascfg"

esp_err_t config_store_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    return err;
}

esp_err_t config_store_load(app_config_t *c)
{
    if (!c) return ESP_ERR_INVALID_ARG;
    *c = (app_config_t){
        .profile = RULE_PROFILE_V37A,
        .serial_baud = 9600,
        .retention_days = 180,
        .rs485_enabled = true,
        .rs232_enabled = true,
        .ble_pin = 630630,
    };
    strcpy(c->vehicle_id, "UNSET");
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READONLY, &h);
    if (err == ESP_ERR_NVS_NOT_FOUND) return ESP_OK;
    if (err != ESP_OK) return err;
    size_t len = sizeof(c->vehicle_id);
    nvs_get_str(h, "vehicle", c->vehicle_id, &len);
    uint8_t p = c->profile, b = c->rs485_enabled;
    nvs_get_u8(h, "profile", &p); c->profile = (rule_profile_t)p;
    nvs_get_u32(h, "baud", &c->serial_baud);
    nvs_get_u16(h, "retention", &c->retention_days);
    nvs_get_u8(h, "rs485", &b); c->rs485_enabled = b;
    b = c->rs232_enabled; nvs_get_u8(h, "rs232", &b); c->rs232_enabled = b;
    nvs_get_u32(h, "ble_pin", &c->ble_pin);
    nvs_close(h);
    return ESP_OK;
}

esp_err_t config_store_set_vehicle(const char *vehicle)
{
    if (!vehicle || !vehicle[0] || strlen(vehicle) >= 24) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NS, NVS_READWRITE, &h), NS, "nvs_open");
    esp_err_t err = nvs_set_str(h, "vehicle", vehicle);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

esp_err_t config_store_set_profile(rule_profile_t profile)
{
    if (profile != RULE_PROFILE_V1 && profile != RULE_PROFILE_V37A) return ESP_ERR_INVALID_ARG;
    nvs_handle_t h;
    ESP_RETURN_ON_ERROR(nvs_open(NS, NVS_READWRITE, &h), NS, "nvs_open");
    esp_err_t err = nvs_set_u8(h, "profile", (uint8_t)profile);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}
