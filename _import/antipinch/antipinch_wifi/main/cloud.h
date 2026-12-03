#pragma once
#include "esp_err.h"
#include "event_engine.h"
#include "record_store.h"
esp_err_t cloud_init(void);
bool cloud_enqueue(const event_record_t *record,void *context);
uint32_t cloud_enqueue_errors(void);
store_stats_t cloud_live_stats(void);
void cloud_update_sample(const event_record_t *sample);
