#pragma once
#include "driving_engine.h"
#include "cJSON.h"
#include "esp_err.h"
esp_err_t driving_settings_init(void);
driving_config_t driving_settings_get(void);
esp_err_t driving_settings_apply(const cJSON *,bool remote);
cJSON *driving_settings_json(void);
