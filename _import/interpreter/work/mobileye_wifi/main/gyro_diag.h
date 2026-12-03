#pragma once
#include <stdint.h>
#include "esp_err.h"
#include "cJSON.h"
esp_err_t gyro_diag_init(void);
void gyro_diag_feed(uint16_t id,const uint8_t *data,uint8_t dlc,uint64_t now,int64_t epoch);
cJSON *gyro_diag_info(void);
