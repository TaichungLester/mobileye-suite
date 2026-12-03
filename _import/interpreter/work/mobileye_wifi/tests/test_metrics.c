#include "../main/event_metrics.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
 event_record_t r={0};r.start_ms=563936;r.last_ms=566659;r.active_ms=2723;
 unsigned codes[]={EV_FCW,EV_UFCW,EV_LDW_LEFT,EV_LDW_RIGHT,EV_PCW,EV_PCW_LEFT,EV_PCW_RIGHT,EV_PCW_FRONT};
 for(unsigned i=0;i<sizeof(codes)/sizeof(codes[0]);i++) {
  r.code=(uint8_t)codes[i];
  for(unsigned v=1;v<=3;v++) {
   r.version=v;r.closed=v==3;
   cJSON *j=cJSON_CreateObject();event_add_metrics(j,&r);
   assert(strcmp(cJSON_GetObjectItem(j,"measurement_type")->valuestring,"count")==0);
   assert(cJSON_GetObjectItem(j,"count")->valuedouble==1);
   assert(!cJSON_HasObjectItem(j,"duration_sec")&&!cJSON_HasObjectItem(j,"active_duration_sec"));
   cJSON_Delete(j);
  }
 }
 puts("PASS all count alarm codes / snapshots and final version remain count=1 / no durations");
 unsigned timed[]={EV_HEADWAY_LOW,EV_PDZ_LEFT,EV_PDZ_RIGHT,EV_PDZ_FRONT,EV_HMW,EV_DEVICE_FAULT};
 for(unsigned i=0;i<sizeof(timed)/sizeof(timed[0]);i++) {
  r.code=(uint8_t)timed[i];cJSON *j=cJSON_CreateObject();event_add_metrics(j,&r);
  assert(strcmp(cJSON_GetObjectItem(j,"measurement_type")->valuestring,"duration")==0);
  assert(!cJSON_HasObjectItem(j,"count"));
  assert(cJSON_GetObjectItem(j,"duration_sec")->valuedouble==2.723);
  cJSON_Delete(j);
 }
 puts("PASS headway / PDZ / other existing duration metrics unchanged");
 return 0;
}
