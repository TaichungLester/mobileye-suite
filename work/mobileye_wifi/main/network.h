#pragma once
#include <stdbool.h>
#include "esp_err.h"
esp_err_t network_init(void);
bool network_connected(void);
const char *network_mac(void);
const char *network_ap_name(void);
