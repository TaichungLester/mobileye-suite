#pragma once
#include "event_metrics.h"
#define DEVICE_TYPE "antipinch"
static inline void compact_time(cJSON *j,const char *key,int64_t t,bool valid) {
 if(valid&&t>0) cJSON_AddNumberToObject(j,key,(double)t);else cJSON_AddNullToObject(j,key);
}
// 防夾 CAN 過期時 antipinch_fault 傳 null，不可當成正常
static inline cJSON *compact_sample(const event_record_t *r) {
 cJSON *j=cJSON_CreateObject();
 bool ok=r->can_valid_mask&1;
 cJSON_AddBoolToObject(j,"antipinch_online",ok);
 if(ok) cJSON_AddBoolToObject(j,"antipinch_fault",(r->fault_bits&(AP_FB_CAMERA|AP_FB_STUCK))!=0);
 else cJSON_AddNullToObject(j,"antipinch_fault");
 cJSON_AddNumberToObject(j,"fault_bits",r->fault_bits);return j;
}
static inline cJSON *compact_event(const event_record_t *r) {
 cJSON *j=cJSON_CreateObject();cJSON_AddStringToObject(j,"code",event_code_name(r->code));
 compact_time(j,"start_time_ms",r->start_epoch_ms,r->time_valid);
 if(r->code==EV_HEARTBEAT) {
  cJSON_AddBoolToObject(j,"can_received",r->can_valid_mask!=0);
  cJSON_AddNumberToObject(j,"can_frames",r->frames);
  cJSON_AddNumberToObject(j,"counter_skips",r->counter_skips);
  return j;
 }
 if(event_is_counted(r->code)) return j;
 event_add_metrics(j,r);
 cJSON_AddNumberToObject(j,"fault_bits",r->fault_bits);
 return j;
}
static inline cJSON *compact_batch(const char *mac,uint32_t version,const event_record_t *sample,
 const event_record_t *events,size_t count,bool poll) {
 cJSON *j=cJSON_CreateObject();
 cJSON_AddStringToObject(j,"schema_version",poll?"adas.v1":"adas.v2");
 cJSON_AddStringToObject(j,"mac",mac);cJSON_AddStringToObject(j,"device_type",DEVICE_TYPE);
 cJSON_AddStringToObject(j,"message_type",poll?"config_poll":"batch");
 cJSON_AddNumberToObject(j,"config_version",version);
 if(!poll) {
  compact_time(j,"sample_time_ms",sample->start_epoch_ms,sample->time_valid);
  cJSON_AddItemToObject(j,"sample",compact_sample(sample));
 }
 cJSON *data=cJSON_AddArrayToObject(j,"data");
 for(size_t i=0;i<count;i++) cJSON_AddItemToArray(data,compact_event(&events[i]));
 return j;
}
