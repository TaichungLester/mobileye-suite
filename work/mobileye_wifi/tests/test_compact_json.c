#include "../main/compact_json.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 event_record_t sample={.speed_valid=1,.speed_kph=60,.headway_valid=1,.headway_ds=12,.time_valid=1,.start_epoch_ms=20000};
 event_record_t e={.code=EV_FCW,.start_epoch_ms=10000,.last_epoch_ms=11000,.time_valid=1,.closed=1,.reason=END_CLEARED};
 cJSON *j=compact_batch("AA:BB:CC:DD:EE:FF",12,&sample,&e,1,false);
 assert(cJSON_GetObjectItem(j,"sample_time_ms")->valuedouble==20000);
 cJSON *r=cJSON_GetArrayItem(cJSON_GetObjectItem(j,"data"),0);
 assert(cJSON_GetObjectItem(r,"start_time_ms")->valuedouble==10000);
 assert(cJSON_GetObjectItem(r,"end_time_ms")->valuedouble==11000);
 assert(cJSON_GetObjectItem(r,"count")->valuedouble==1);
 const char *removed[]={"event_id","version","vehicle_no","source_can_id","start_uptime_ms","measurement_type","speed_kph","dropped_event"};
 for(unsigned i=0;i<sizeof(removed)/sizeof(removed[0]);i++) assert(!cJSON_HasObjectItem(r,removed[i]));
 assert(!cJSON_HasObjectItem(j,"sent_time_ms"));
 assert(cJSON_GetObjectItem(cJSON_GetObjectItem(j,"sample"),"estimated_distance_m")->valuedouble==20);
 cJSON_Delete(j);
 j=compact_batch("AA:BB:CC:DD:EE:FF",12,&sample,NULL,0,false);
 assert(cJSON_GetArraySize(cJSON_GetObjectItem(j,"data"))==0&&cJSON_IsObject(cJSON_GetObjectItem(j,"sample")));cJSON_Delete(j);
 sample=(event_record_t){0};e.time_valid=0;
 j=compact_batch("AA:BB:CC:DD:EE:FF",12,&sample,&e,1,false);
 assert(cJSON_IsNull(cJSON_GetObjectItem(j,"sample_time_ms")));
 assert(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(j,"data"),0),"start_time_ms")));cJSON_Delete(j);
 e.code=EV_HEARTBEAT;e.can_valid_mask=3;j=compact_event(&e);
 assert(cJSON_IsTrue(cJSON_GetObjectItem(j,"can_received")));assert(!cJSON_HasObjectItem(j,"dropped_heartbeat"));cJSON_Delete(j);
 puts("PASS distinct event/sample times / short ended alarm / empty periodic sample / compact fields / null / heartbeat");
}
