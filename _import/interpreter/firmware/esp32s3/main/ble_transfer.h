#pragma once
#include <stddef.h>
#include "config_store.h"
#include "esp_err.h"

esp_err_t ble_transfer_init(const app_config_t *config);
void ble_transfer_publish_live(const char *data, size_t length);
