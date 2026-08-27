#pragma once
#include <stddef.h>
#include "adas_types.h"
#include "config_store.h"
#include "esp_err.h"

esp_err_t board_io_init(const app_config_t *config);
void board_write_outputs(const char *data, size_t length);
void board_set_630_alert(bool active);
