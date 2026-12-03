#include "event_engine.h"
#include <string.h>

const char *event_code_name(uint8_t c) {
 return c==EV_ANTIPINCH_FAULT?"ANTIPINCH_FAULT":c==EV_STATE?"VEHICLE_STATE":c==EV_HEARTBEAT?"DEVICE_STATUS":"UNKNOWN";
}
const char *event_end_name(uint8_t c) { static const char *n[]={"ongoing","cleared","data_lost","monitor_disabled","reboot"}; return c<5?n[c]:"unknown"; }
void engine_init(event_engine_t *e,uint64_t boot,const engine_config_t *cfg,event_sink_t sink,void *ctx) {
 memset(e,0,sizeof(*e)); e->config=*cfg; e->boot_id=boot; e->sink=sink; e->context=ctx; e->last_counter=-1;
}
static bool fresh(const event_engine_t *e,uint64_t now) { return e->seen && now-e->received_ms<=e->config.stale_ms; }
static bool stuck(const event_engine_t *e) { return e->same_counter>=AP_STUCK_FRAMES; }
static void values(event_engine_t *e,event_record_t *r,uint64_t now) {
 bool ok=fresh(e,now);
 r->can_valid_mask=ok?1:0;
 r->fault_bits=ok?((e->data[AP_FAULT_BYTE]&AP_FAULT_MASK)?AP_FB_CAMERA:0)|(stuck(e)?AP_FB_STUCK:0):AP_FB_STALE;
 r->counter=e->data[AP_COUNTER_BYTE]&AP_COUNTER_MASK;
 r->frames=e->frames; r->counter_skips=e->counter_skips;
}
event_record_t engine_state(event_engine_t *e,uint8_t code,uint64_t now,int64_t epoch) {
 event_record_t r={0}; r.boot_id=e->boot_id; r.id=code==EV_STATE?0:++e->next_id; r.version=1; r.code=code; r.closed=1;
 r.start_ms=r.last_ms=now; r.start_epoch_ms=r.last_epoch_ms=epoch; r.time_valid=epoch>0; r.config_version=e->config.config_version;
 memcpy(r.vehicle_no,e->config.vehicle_no,sizeof(r.vehicle_no));
 values(e,&r,now); return r;
}
static bool emit(event_engine_t *e,event_tracker_t *t) {
 if(!t->dirty) return true;
 event_record_t r=t->record; r.version++;
 if(e->sink && !e->sink(&r,e->context)) return false;
 t->record.version=r.version; t->dirty=false; return true;
}
static bool close_event(event_engine_t *e,event_tracker_t *t,uint8_t reason) {
 if(!t->record.closed) {t->record.closed=1; t->record.reason=reason;}
 t->dirty=true;
 if(!emit(e,t)) return false;
 t->open=false; t->last_positive=false; return true;
}
static void observe(event_engine_t *e,int code,bool on,uint64_t now,int64_t epoch) {
 event_tracker_t *t=&e->tracker[code];
 if(t->open && t->record.closed && !close_event(e,t,t->record.reason)) return;
 if(!(e->config.enabled_mask&(1u<<code))) { if(t->open) close_event(e,t,END_MONITOR_DISABLED); return; }
 if(t->open && now-t->record.last_ms>t->gap_ms) {
  if(!close_event(e,t,END_CLEARED)) return;
 }
 if(on && !t->open) {
  memset(t,0,sizeof(*t)); t->open=true; t->gap_ms=e->config.merge_ms;
  t->record=engine_state(e,(uint8_t)code,now,epoch); t->record.closed=0; t->record.version=0;
 }
 if(!t->open) return;
 // Zero-order hold from the previous observed state, bounded by CAN validity.
 if(t->last_positive && on && now-t->last_observed_ms<=e->config.stale_ms) t->record.active_ms+=now-t->last_observed_ms;
 t->last_observed_ms=now; t->last_positive=on;
 if(on) {
  // 事件期間出現過的故障位元全部保留，例如先鏡頭失效、後來又停擺
  uint8_t seen=t->record.fault_bits;
  t->record.last_ms=now;
  // Never mix an uncalibrated beginning with a calibrated ending.
  if(t->record.time_valid && epoch>0) t->record.last_epoch_ms=epoch;
  else { t->record.time_valid=0; t->record.start_epoch_ms=t->record.last_epoch_ms=0; }
  values(e,&t->record,now);
  t->record.fault_bits|=seen;
 }
 t->dirty=true;
}
void engine_feed(event_engine_t *e,uint32_t id,bool extended,const uint8_t *d,uint8_t dlc,uint64_t now,int64_t epoch) {
 if(!extended || id!=AP_CAN_ID || dlc!=8) return;
 // A late frame must not extend an episode through an unobserved CAN outage.
 if(e->seen && now-e->received_ms>e->config.stale_ms) {
  for(int c=0;c<EV_COUNT;c++) if(e->tracker[c].open) close_event(e,&e->tracker[c],END_DATA_LOST);
  e->last_counter=-1; e->same_counter=0;
 }
 uint8_t counter=d[AP_COUNTER_BYTE]&AP_COUNTER_MASK;
 if(e->last_counter>=0) {
  if(counter==e->last_counter) { if(e->same_counter<255) e->same_counter++; }
  else {
   if(counter!=((e->last_counter+1)&AP_COUNTER_MASK)) e->counter_skips++;
   e->same_counter=0;
  }
 }
 e->last_counter=counter;
 memcpy(e->data,d,8); e->received_ms=now; e->seen=true; e->frames++;
 observe(e,EV_ANTIPINCH_FAULT,(d[AP_FAULT_BYTE]&AP_FAULT_MASK)||stuck(e),now,epoch);
}
void engine_tick(event_engine_t *e,uint64_t now,int64_t epoch) {
 (void)epoch;
 for(int c=0;c<EV_COUNT;c++) {
  event_tracker_t *t=&e->tracker[c]; if(!t->open) continue;
  if(!fresh(e,now)) close_event(e,t,END_DATA_LOST);
  else if(now-t->record.last_ms>t->gap_ms) close_event(e,t,END_CLEARED);
 }
}
void engine_flush(event_engine_t *e) { for(int c=0;c<EV_COUNT;c++) if(e->tracker[c].open || e->tracker[c].dirty) emit(e,&e->tracker[c]); }
