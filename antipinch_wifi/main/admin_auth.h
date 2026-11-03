#pragma once
#include <stdbool.h>
#include "esp_http_server.h"
esp_err_t admin_auth_init(const char *realm);
bool admin_auth_allowed(httpd_req_t *req);
esp_err_t admin_auth_change(const char *old_password,const char *new_password);
bool admin_auth_is_default(void);
