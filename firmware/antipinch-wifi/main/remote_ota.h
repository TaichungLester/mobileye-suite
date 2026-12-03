#pragma once
#include <stdbool.h>
#include "esp_err.h"
#include "cJSON.h"
esp_err_t remote_ota_init(void);
void remote_ota_reply(const cJSON *reply,unsigned site,const char *reply_url);
cJSON *remote_ota_info(void);
esp_err_t remote_ota_set_enabled(bool enabled);
void remote_ota_confirm_boot(void);
