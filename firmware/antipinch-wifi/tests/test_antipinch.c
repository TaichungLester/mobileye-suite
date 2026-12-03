#include "../main/event_engine.h"
#include "../main/compact_json.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static event_record_t out[64];
static int outs;
static bool sink(const event_record_t *r,void *ctx) {(void)ctx;out[outs++]=*r;return true;}
static void frame(uint8_t d[8],uint8_t fault,uint8_t counter) {memset(d,0,8);d[AP_FAULT_BYTE]=fault;d[AP_COUNTER_BYTE]=counter&0x0F;}
static event_record_t last_closed(void) {for(int i=outs-1;i>=0;i--) if(out[i].closed) return out[i];assert(0);return out[0];}
static void init(event_engine_t *e) {
 engine_config_t c={.merge_ms=3000,.stale_ms=1500,.config_version=1,.enabled_mask=1};
 engine_init(e,7,&c,sink,NULL);outs=0;
}
int main(void) {
 event_engine_t e;uint8_t d[8];uint64_t t=1000;
 // 正常：Byte1=0x00、counter 每包 +1 => 沒有事件
 init(&e);
 for(int i=0;i<40;i++,t+=50) {frame(d,0x00,i);engine_feed(&e,AP_CAN_ID,true,d,8,t,0);engine_tick(&e,t,0);engine_flush(&e);}
 assert(outs==0);
 event_record_t s=engine_state(&e,EV_STATE,t,0);
 assert(s.can_valid_mask==1&&s.fault_bits==0&&s.frames==40&&s.counter_skips==0);
 puts("PASS normal frames produce no event");

 // 其他 ID、標準幀、DLC 不對都忽略
 frame(d,0x02,0);
 engine_feed(&e,0x18FFA2D9,true,d,8,t,0);engine_feed(&e,AP_CAN_ID&0x7FF,false,d,8,t,0);engine_feed(&e,AP_CAN_ID,true,d,7,t,0);
 assert(engine_state(&e,EV_STATE,t,0).frames==40&&outs==0);
 puts("PASS other IDs / standard / short frames ignored");

 // 鏡頭失效 2 秒後恢復：一筆 ANTIPINCH_FAULT，fault_bits=1，持續約 2 秒
 init(&e);t=1000;int cnt=0;
 for(int i=0;i<10;i++,t+=50) {frame(d,0,cnt++);engine_feed(&e,AP_CAN_ID,true,d,8,t,1700000000000+t);}
 for(int i=0;i<41;i++,t+=50) {frame(d,0x02,cnt++);engine_feed(&e,AP_CAN_ID,true,d,8,t,1700000000000+t);engine_tick(&e,t,0);engine_flush(&e);}
 for(int i=0;i<80;i++,t+=50) {frame(d,0x00,cnt++);engine_feed(&e,AP_CAN_ID,true,d,8,t,1700000000000+t);engine_tick(&e,t,0);engine_flush(&e);}
 event_record_t f=last_closed();
 assert(f.code==EV_ANTIPINCH_FAULT&&f.fault_bits==AP_FB_CAMERA&&f.reason==END_CLEARED);
 assert(f.active_ms==2000&&f.time_valid&&f.start_epoch_ms==1700000000000+1500);
 cJSON *j=compact_event(&f);
 assert(!strcmp(cJSON_GetObjectItem(j,"code")->valuestring,"ANTIPINCH_FAULT"));
 assert(cJSON_GetObjectItem(j,"active_duration_sec")->valuedouble==2.0);
 assert(cJSON_GetObjectItem(j,"fault_bits")->valuedouble==1);
 assert(!cJSON_HasObjectItem(j,"duration_sec")&&!cJSON_HasObjectItem(j,"measurement_type"));
 cJSON_Delete(j);
 puts("PASS camera fault episode: one event, duration, fault_bits=1");

 // counter 卡住：防夾還在送但 counter 不動 => stuck，fault_bits=2
 init(&e);t=1000;
 for(int i=0;i<10;i++,t+=50) {frame(d,0,i);engine_feed(&e,AP_CAN_ID,true,d,8,t,0);}
 for(int i=0;i<10;i++,t+=50) {frame(d,0,9);engine_feed(&e,AP_CAN_ID,true,d,8,t,0);engine_flush(&e);}
 s=engine_state(&e,EV_STATE,t,0);assert(s.fault_bits==AP_FB_STUCK);
 assert(outs>0&&out[outs-1].code==EV_ANTIPINCH_FAULT&&(out[outs-1].fault_bits&AP_FB_STUCK));
 puts("PASS frozen counter flagged as stuck");

 // 跳號計數、0F->00 回捲不算跳號
 init(&e);t=1000;
 int seq[]={14,15,0,1,3,4};
 for(int i=0;i<6;i++,t+=50) {frame(d,0,seq[i]);engine_feed(&e,AP_CAN_ID,true,d,8,t,0);}
 assert(engine_state(&e,EV_STATE,t,0).counter_skips==1);
 puts("PASS counter wrap and skip count");

 // CAN 斷訊：事件以 data_lost 結束，sample 標記過期，JSON antipinch_fault=null
 init(&e);t=1000;
 for(int i=0;i<10;i++,t+=50) {frame(d,0x02,i);engine_feed(&e,AP_CAN_ID,true,d,8,t,0);engine_flush(&e);}
 t+=2000;engine_tick(&e,t,0);
 f=last_closed();assert(f.reason==END_DATA_LOST);
 s=engine_state(&e,EV_STATE,t,0);assert(s.can_valid_mask==0&&s.fault_bits==AP_FB_STALE);
 j=compact_sample(&s);
 assert(cJSON_IsFalse(cJSON_GetObjectItem(j,"antipinch_online"))&&cJSON_IsNull(cJSON_GetObjectItem(j,"antipinch_fault")));
 cJSON_Delete(j);
 // 恢復後 counter 重新開始追蹤，不把斷訊期間算成跳號
 frame(d,0,3);engine_feed(&e,AP_CAN_ID,true,d,8,t,0);
 assert(engine_state(&e,EV_STATE,t,0).counter_skips==0);
 puts("PASS CAN loss closes event as data_lost, sample reports unknown");

 // 心跳與批次外層
 init(&e);t=1000;
 for(int i=0;i<5;i++,t+=50) {frame(d,0,i);engine_feed(&e,AP_CAN_ID,true,d,8,t,0);}
 event_record_t hb=engine_state(&e,EV_HEARTBEAT,t,1700000000000);
 s=engine_state(&e,EV_STATE,t,1700000000000);
 j=compact_batch("28:84:85:00:00:01",3,&s,&hb,1,false);
 assert(!strcmp(cJSON_GetObjectItem(j,"schema_version")->valuestring,"adas.v2"));
 assert(!strcmp(cJSON_GetObjectItem(j,"device_type")->valuestring,"antipinch"));
 cJSON *sm=cJSON_GetObjectItem(j,"sample");
 assert(cJSON_IsTrue(cJSON_GetObjectItem(sm,"antipinch_online"))&&cJSON_IsFalse(cJSON_GetObjectItem(sm,"antipinch_fault")));
 cJSON *h=cJSON_GetArrayItem(cJSON_GetObjectItem(j,"data"),0);
 assert(!strcmp(cJSON_GetObjectItem(h,"code")->valuestring,"DEVICE_STATUS"));
 assert(cJSON_IsTrue(cJSON_GetObjectItem(h,"can_received"))&&cJSON_GetObjectItem(h,"can_frames")->valuedouble==5);
 assert(!cJSON_HasObjectItem(h,"mobileye_error_code"));
 char *text=cJSON_PrintUnformatted(j);puts(text);cJSON_free(text);cJSON_Delete(j);
 puts("PASS batch envelope and DEVICE_STATUS heartbeat");
 return 0;
}
