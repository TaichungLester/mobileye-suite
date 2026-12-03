#pragma once
#include <stdbool.h>
#include "esp_http_server.h"
#include "cJSON.h"
bool web_ota_busy(void);
esp_err_t web_ota_upload(httpd_req_t *req);
cJSON *web_ota_info(void);
void web_ota_tick(void);
void web_ota_health_confirm(void);
bool web_ota_claim(void);
void web_ota_release(void);
void web_ota_schedule_reboot(void);
