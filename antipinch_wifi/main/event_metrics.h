#pragma once
#include "event_engine.h"
#include "cJSON.h"

// ANTIPINCH_FAULT 是持續型；目前沒有次數型事件。
static inline bool event_is_counted(uint8_t code) {
 (void)code; return false;
}
static inline void event_add_metrics(cJSON *j,const event_record_t *r) {
 uint64_t span=r->last_ms>=r->start_ms?r->last_ms-r->start_ms:0;
 cJSON_AddNumberToObject(j,"active_duration_sec",(r->active_ms>span?span:r->active_ms)/1000.0);
}
