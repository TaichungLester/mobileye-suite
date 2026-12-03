#pragma once
#include <stdbool.h>
#include <time.h>
#include "esp_err.h"

esp_err_t rtc_pcf85063_init(void);
esp_err_t rtc_pcf85063_get(struct tm *timeinfo, bool *valid);
esp_err_t rtc_pcf85063_set(const struct tm *timeinfo);
esp_err_t rtc_pcf85063_sync_system(void);
