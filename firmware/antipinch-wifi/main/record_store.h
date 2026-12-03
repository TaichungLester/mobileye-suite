#pragma once
#include "esp_err.h"
#include "event_engine.h"
#define STORE_BATCH_MAX 16
typedef struct { uint32_t slot; uint64_t sequence; event_record_t record; } store_item_t;
typedef struct { uint32_t pending[2], used, capacity, dropped[3], corrupt, write_errors; } store_stats_t;
esp_err_t store_init(void);
esp_err_t store_put(const event_record_t *record);
size_t store_batch(unsigned endpoint,store_item_t *items,size_t capacity,uint64_t sequence_limit);
uint64_t store_highwater(void);
esp_err_t store_ack(unsigned endpoint,const store_item_t *items,size_t count);
store_stats_t store_stats(void);
void store_expire(void);
