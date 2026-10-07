#pragma once
#include <stdbool.h>
#include "esp_err.h"
esp_err_t status_led_init(void);
void status_led_upload_start(void);
void status_led_upload_end(bool success);
