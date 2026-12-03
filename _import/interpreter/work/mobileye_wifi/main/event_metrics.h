#pragma once
#include "event_engine.h"
#include "cJSON.h"

static inline bool event_is_counted(uint8_t code) {
 return code==EV_FCW || code==EV_UFCW || code==EV_LDW_LEFT || code==EV_LDW_RIGHT ||
        code==EV_PCW || code==EV_PCW_LEFT || code==EV_PCW_RIGHT || code==EV_PCW_FRONT ||
        (code>=EV_HARSH_ACCEL_M&&code<=EV_HARSH_TURN);
}
// Each unique episode is one occurrence. Later versions are replacements,
// not additional occurrences; the backend must deduplicate by event_id.
static inline void event_add_metrics(cJSON *j,const event_record_t *r) {
 if(event_is_counted(r->code)) {
  cJSON_AddStringToObject(j,"measurement_type","count");
  cJSON_AddNumberToObject(j,"count",1);
 } else {
  uint64_t span=r->last_ms>=r->start_ms?r->last_ms-r->start_ms:0;
  cJSON_AddStringToObject(j,"measurement_type","duration");
  cJSON_AddNumberToObject(j,"duration_sec",span/1000.0);
  cJSON_AddNumberToObject(j,"active_duration_sec",(r->active_ms>span?span:r->active_ms)/1000.0);
 }
}
