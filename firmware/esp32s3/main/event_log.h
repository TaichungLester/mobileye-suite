#pragma once
#include <stddef.h>
#include <stdint.h>
#include "adas_types.h"
#include "esp_err.h"

esp_err_t event_log_init(const char *vehicle_id, uint16_t retention_days);
esp_err_t event_log_set_vehicle(const char *vehicle_id);
void event_log_transition(const rule_event_t *event);
int event_log_list(char *out, size_t out_size);
int event_log_read(const char *filename, size_t offset, uint8_t *out, size_t max_len);
