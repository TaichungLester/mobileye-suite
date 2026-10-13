#pragma once
#include "event_metrics.h"
#include <math.h>
static inline void compact_time(cJSON *j,const char *key,int64_t t,bool valid) {
 if(valid&&t>0) cJSON_AddNumberToObject(j,key,(double)t);else cJSON_AddNullToObject(j,key);
}
static inline cJSON *compact_sample(const event_record_t *r) {
 cJSON *j=cJSON_CreateObject();
 if(r->speed_valid) cJSON_AddNumberToObject(j,"speed_kph",r->speed_kph);else cJSON_AddNullToObject(j,"speed_kph");
 if(r->headway_valid) cJSON_AddNumberToObject(j,"headway_sec",r->headway_ds/10.0);else cJSON_AddNullToObject(j,"headway_sec");
 if(r->speed_valid&&r->headway_valid) cJSON_AddNumberToObject(j,"estimated_distance_m",round(r->speed_kph/3.6*(r->headway_ds/10.0)*100)/100);
 else cJSON_AddNullToObject(j,"estimated_distance_m");
 cJSON_AddNumberToObject(j,"fault_bits",r->fault_bits);return j;
}
static inline cJSON *compact_event(const event_record_t *r) {
 cJSON *j=cJSON_CreateObject();cJSON_AddStringToObject(j,"code",event_code_name(r->code));
 compact_time(j,"start_time_ms",r->start_epoch_ms,r->time_valid);
 if(r->code==EV_HEARTBEAT) {
  cJSON_AddBoolToObject(j,"can_received",r->can_valid_mask!=0);return j;
 }
 compact_time(j,"last_seen_time_ms",r->last_epoch_ms,r->time_valid);
 compact_time(j,"end_time_ms",r->last_epoch_ms,r->time_valid&&r->closed);
 cJSON_AddBoolToObject(j,"ongoing",!r->closed);
 cJSON_AddStringToObject(j,"end_reason",event_end_name(r->reason));
 event_add_metrics(j,r);cJSON_DeleteItemFromObjectCaseSensitive(j,"measurement_type");
 if(r->code==EV_HEADWAY_LOW) {
  cJSON_AddNumberToObject(j,"headway_threshold_sec",r->threshold_ds/10.0);
  if(r->min_headway_ds) cJSON_AddNumberToObject(j,"min_headway_sec",r->min_headway_ds/10.0);
  else cJSON_AddNullToObject(j,"min_headway_sec");
 }
 if(r->code==EV_DEVICE_FAULT) cJSON_AddNumberToObject(j,"fault_bits",r->fault_bits);
 return j;
}
static inline cJSON *compact_batch(const char *mac,uint32_t version,const event_record_t *sample,
 const event_record_t *events,size_t count,bool poll) {
 cJSON *j=cJSON_CreateObject();
 cJSON_AddStringToObject(j,"schema_version",poll?"adas.v1":"adas.v2");
 cJSON_AddStringToObject(j,"mac",mac);cJSON_AddStringToObject(j,"message_type",poll?"config_poll":"batch");
 cJSON_AddNumberToObject(j,"config_version",version);
 if(!poll) {
  compact_time(j,"sample_time_ms",sample->start_epoch_ms,sample->time_valid);
  cJSON_AddItemToObject(j,"sample",compact_sample(sample));
 }
 cJSON *data=cJSON_AddArrayToObject(j,"data");
 for(size_t i=0;i<count;i++) cJSON_AddItemToArray(data,compact_event(&events[i]));
 return j;
}
