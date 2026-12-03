#include "../main/compact_json.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 event_record_t sample={.speed_valid=1,.speed_kph=60,.headway_valid=1,.headway_ds=12,.time_valid=1,.start_epoch_ms=20000,.can_valid_mask=1,.front_vehicle_detected=1};
 event_record_t e={.code=EV_FCW,.start_epoch_ms=10000,.last_epoch_ms=11000,.time_valid=1,.closed=1,.reason=END_CLEARED};
 cJSON *j=compact_batch("AA:BB:CC:DD:EE:FF",12,&sample,&e,1,false);
 assert(cJSON_GetObjectItem(j,"sample_time_ms")->valuedouble==20000);
 cJSON *r=cJSON_GetArrayItem(cJSON_GetObjectItem(j,"data"),0);
 assert(cJSON_GetObjectItem(r,"start_time_ms")->valuedouble==10000);
 assert(cJSON_GetArraySize(r)==2);
 assert(!cJSON_HasObjectItem(r,"count"));
 const char *removed[]={"event_id","version","vehicle_no","source_can_id","start_uptime_ms","measurement_type","speed_kph","dropped_event"};
 for(unsigned i=0;i<sizeof(removed)/sizeof(removed[0]);i++) assert(!cJSON_HasObjectItem(r,removed[i]));
 assert(!cJSON_HasObjectItem(j,"sent_time_ms"));
 assert(cJSON_GetObjectItem(cJSON_GetObjectItem(j,"sample"),"estimated_distance_m")->valuedouble==20);
 cJSON_Delete(j);
 j=compact_sample(&sample);assert(cJSON_IsTrue(cJSON_GetObjectItem(j,"front_vehicle_detected")));cJSON_Delete(j);
 sample.headway_valid=0;
 j=compact_sample(&sample);assert(cJSON_IsTrue(cJSON_GetObjectItem(j,"front_vehicle_detected")));
 assert(cJSON_IsNull(cJSON_GetObjectItem(j,"headway_sec")));assert(cJSON_IsNull(cJSON_GetObjectItem(j,"estimated_distance_m")));cJSON_Delete(j);
 sample.front_vehicle_detected=0;
 j=compact_sample(&sample);assert(cJSON_IsFalse(cJSON_GetObjectItem(j,"front_vehicle_detected")));cJSON_Delete(j);
 sample.can_valid_mask=2;
 j=compact_sample(&sample);assert(cJSON_IsNull(cJSON_GetObjectItem(j,"front_vehicle_detected")));cJSON_Delete(j);
 puts("PASS front vehicle true / false / stale unknown / present without headway value");
 for(unsigned code=0;code<EV_COUNT;code++) {
  e.code=code;j=compact_event(&e);
  assert(!cJSON_HasObjectItem(j,"last_seen_time_ms"));
  assert(!cJSON_HasObjectItem(j,"end_time_ms"));
  assert(!cJSON_HasObjectItem(j,"end_reason"));
  if(event_is_counted(code)) {
   assert(cJSON_GetArraySize(j)==2);
   assert(!cJSON_HasObjectItem(j,"ongoing"));
   assert(!cJSON_HasObjectItem(j,"count"));
  } else {
   assert(!cJSON_HasObjectItem(j,"ongoing"));
   assert(!cJSON_HasObjectItem(j,"duration_sec"));
   assert(cJSON_IsNumber(cJSON_GetObjectItem(j,"active_duration_sec")));
  }
  cJSON_Delete(j);
 }
 for(unsigned code=EV_HARSH_ACCEL_M;code<=EV_HARSH_TURN;code++) {
  e.code=code;j=compact_event(&e);assert(cJSON_GetArraySize(j)==2);
  assert(!strcmp(cJSON_GetObjectItem(j,"code")->valuestring,event_code_name(code)));
  assert(!cJSON_HasObjectItem(j,"count")&&!cJSON_HasObjectItem(j,"active_duration_sec"));cJSON_Delete(j);
 }
 e.code=EV_PDZ_FRONT;e.closed=0;j=compact_event(&e);
 assert(!cJSON_HasObjectItem(j,"ongoing"));cJSON_Delete(j);
 e.start_ms=100;e.last_ms=5400;e.active_ms=5000;j=compact_event(&e);
 assert(!cJSON_HasObjectItem(j,"duration_sec"));
 assert(cJSON_GetObjectItem(j,"active_duration_sec")->valuedouble==5);
 assert(e.last_ms-e.start_ms==5300&&e.active_ms==5000);cJSON_Delete(j);
 puts("PASS upload omits total duration / active duration preserved / internal span unchanged");
 e.code=EV_HEADWAY_LOW;j=compact_batch("AA:BB:CC:DD:EE:FF",12,&sample,&e,1,false);
 assert(cJSON_GetArraySize(cJSON_GetObjectItem(j,"data"))==0);cJSON_Delete(j);
 puts("PASS retired HEADWAY_LOW never serialized in batch");
 j=compact_batch("AA:BB:CC:DD:EE:FF",12,&sample,NULL,0,false);
 assert(cJSON_GetArraySize(cJSON_GetObjectItem(j,"data"))==0&&cJSON_IsObject(cJSON_GetObjectItem(j,"sample")));cJSON_Delete(j);
 sample=(event_record_t){0};e.time_valid=0;e.code=EV_FCW;
 j=compact_batch("AA:BB:CC:DD:EE:FF",12,&sample,&e,1,false);
 assert(cJSON_IsNull(cJSON_GetObjectItem(j,"sample_time_ms")));
 assert(cJSON_IsNull(cJSON_GetObjectItem(cJSON_GetArrayItem(cJSON_GetObjectItem(j,"data"),0),"start_time_ms")));cJSON_Delete(j);
 e.code=EV_HEARTBEAT;e.can_valid_mask=3;j=compact_event(&e);
 assert(cJSON_IsTrue(cJSON_GetObjectItem(j,"can_received")));assert(!cJSON_HasObjectItem(j,"dropped_heartbeat"));cJSON_Delete(j);
 puts("PASS distinct event/sample times / short ended alarm / empty periodic sample / compact fields / null / heartbeat");
 event_engine_t engine;engine_config_t cfg={.stale_ms=1500};engine_init(&engine,1,&cfg,NULL,NULL);
 uint8_t frame[8]={0};frame[3]=0x28;engine_feed(&engine,0x700,frame,8,100,10000);
 e=engine_state(&engine,EV_HEARTBEAT,100,10000);j=compact_event(&e);
 assert(cJSON_GetObjectItem(j,"mobileye_error_code")->valuedouble==20);cJSON_Delete(j);
 frame[3]=0x29;engine_feed(&engine,0x700,frame,8,200,10100);
 e=engine_state(&engine,EV_HEARTBEAT,200,10100);j=compact_event(&e);
 assert(cJSON_GetObjectItem(j,"mobileye_error_code")->valuedouble==0);cJSON_Delete(j);
 e=engine_state(&engine,EV_HEARTBEAT,2000,12000);j=compact_event(&e);
 assert(cJSON_IsNull(cJSON_GetObjectItem(j,"mobileye_error_code")));cJSON_Delete(j);
 puts("PASS ER20 / no error ignores code bits / stale error unknown");
}
