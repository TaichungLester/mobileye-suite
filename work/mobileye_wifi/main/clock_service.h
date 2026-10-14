#pragma once
#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"
esp_err_t clock_init(void);
void clock_start_sntp(void);
int64_t clock_epoch_ms(void);
uint64_t clock_mono_ms(void);
uint64_t clock_age_ms(void);
void clock_age_floor(uint64_t value);
void clock_checkpoint(void);
bool clock_network_synced(void);
