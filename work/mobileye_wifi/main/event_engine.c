#include "event_engine.h"
#include <string.h>

static const uint16_t ids[5]={0x700,0x760,0x610,0x620,0x630};
static const char *names[EV_COUNT]={"HMW","HEADWAY_LOW","FCW","UFCW","LDW_LEFT","LDW_RIGHT","PCW","PCW_LEFT","PCW_RIGHT","PCW_FRONT","PDZ_LEFT","PDZ_RIGHT","PDZ_FRONT","DEVICE_FAULT"};
const char *event_code_name(uint8_t c) { return c<EV_COUNT?names[c]:c==EV_STATE?"VEHICLE_STATE":c==EV_HEARTBEAT?"DEVICE_STATUS":"UNKNOWN"; }
const char *event_end_name(uint8_t c) { static const char *n[]={"ongoing","cleared","data_lost","monitor_disabled","reboot"}; return c<5?n[c]:"unknown"; }
void engine_init(event_engine_t *e,uint64_t boot,const engine_config_t *cfg,event_sink_t sink,void *ctx) {
 memset(e,0,sizeof(*e)); e->config=*cfg; e->boot_id=boot; e->sink=sink; e->context=ctx;
}
static bool fresh(const event_engine_t *e,int i,uint64_t now) { return (e->seen_mask&(1u<<i)) && now-e->received_ms[i]<=e->config.stale_ms; }
static void values(event_engine_t *e,event_record_t *r,uint64_t now) {
 r->speed_valid=fresh(e,1,now) && (e->data[1][1]&0x80) && e->data[1][2]!=255;
 r->speed_kph=r->speed_valid?e->data[1][2]:0;
 uint16_t hw=e->data[0][2]>>1;
 // Old ME6 DBC describes raw zero as out of measurement range. Never treat it as 0-second following.
 r->headway_valid=fresh(e,0,now) && (e->data[0][2]&1) && hw>0 && hw<=99;
 r->headway_ds=r->headway_valid?hw:0;
 r->can_valid_mask=0;
 for(int i=0;i<5;i++) if(fresh(e,i,now)) r->can_valid_mask|=1u<<i;
 r->fault_bits=fresh(e,0,now)?((e->data[0][4]>>6)&3)|((e->data[0][5]&0x20)?4:0)|((e->data[0][3]&1)?0:8):16;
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
static void observe(event_engine_t *e,int code,uint16_t source,bool on,uint64_t now,int64_t epoch) {
 event_tracker_t *t=&e->tracker[code];
 if(t->open && t->record.closed && !close_event(e,t,t->record.reason)) return;
 // Disabling upload mid-event closes its existing history instead of stranding an open record.
 if(!(e->config.enabled_mask&(1u<<code))) { if(t->open) close_event(e,t,END_MONITOR_DISABLED); return; }
 if(t->open && now-t->record.last_ms>t->gap_ms) {
  if(!close_event(e,t,END_CLEARED)) return;
 }
 if(on && !t->open) {
  memset(t,0,sizeof(*t)); t->open=true;
  t->gap_ms=code>=EV_PDZ_LEFT && code<=EV_PDZ_FRONT?e->config.pdz_merge_ms:e->config.merge_ms;
  t->record=engine_state(e,(uint8_t)code,now,epoch); t->record.closed=0; t->record.version=0;
  t->record.source=source; t->record.threshold_ds=code==EV_HEADWAY_LOW?e->config.threshold_ds:0;
  t->record.min_headway_ds=t->record.headway_valid?t->record.headway_ds:0;
 }
 if(!t->open) return;
 // Zero-order hold from the previous observed state, bounded by CAN validity.
 if(t->last_positive && on && now-t->last_observed_ms<=e->config.stale_ms) t->record.active_ms+=now-t->last_observed_ms;
 t->last_observed_ms=now; t->last_positive=on;
 if(on) {
  t->record.last_ms=now;
  // Never mix an uncalibrated beginning with a calibrated ending.
  if(t->record.time_valid && epoch>0) t->record.last_epoch_ms=epoch;
  else { t->record.time_valid=0; t->record.start_epoch_ms=t->record.last_epoch_ms=0; }
  values(e,&t->record,now);
  if(t->record.headway_valid && (!t->record.min_headway_ds || t->record.headway_ds<t->record.min_headway_ds)) t->record.min_headway_ds=t->record.headway_ds;
 }
 t->dirty=true;
}
void engine_feed(event_engine_t *e,uint16_t id,const uint8_t *d,uint8_t dlc,uint64_t now,int64_t epoch) {
 if(dlc!=8) return;
 int slot=-1; for(int i=0;i<5;i++) if(ids[i]==id) slot=i;
 if(slot<0) return;
 // A late frame must not extend an episode through an unobserved CAN outage.
 if((e->seen_mask&(1u<<slot)) && now-e->received_ms[slot]>e->config.stale_ms)
  for(int c=0;c<EV_COUNT;c++) if(e->tracker[c].open && e->tracker[c].record.source==id) close_event(e,&e->tracker[c],END_DATA_LOST);
 memcpy(e->data[slot],d,8); e->received_ms[slot]=now; e->seen_mask|=1u<<slot;
 if(id==0x760) return;
 int sound=d[0]&7;
 if(id==0x700) {
  observe(e,EV_HMW,id,sound==3,now,epoch);
  observe(e,EV_FCW,id,(d[4]&8)!=0,now,epoch);
  // UFCW has no separately documented bit in the standard 0x700 frame: sound type 5 is authoritative.
  observe(e,EV_UFCW,id,sound==5,now,epoch);
  observe(e,EV_LDW_LEFT,id,(d[4]&2)!=0,now,epoch);
  observe(e,EV_LDW_RIGHT,id,(d[4]&4)!=0,now,epoch);
  observe(e,EV_PCW,id,(d[5]&2)!=0,now,epoch);
  observe(e,EV_DEVICE_FAULT,id,(d[4]&0xc0)||(d[5]&0x20)||!(d[3]&1),now,epoch);
  event_record_t v={0}; values(e,&v,now);
  // Headway_valid is the Mobileye gate. No independently configured speed cutoff.
  if(!v.headway_valid) {
   if(e->tracker[EV_HEADWAY_LOW].open) close_event(e,&e->tracker[EV_HEADWAY_LOW],END_MONITOR_DISABLED);
  } else {
   event_tracker_t *h=&e->tracker[EV_HEADWAY_LOW];
   if(h->open && now-h->record.last_ms>h->gap_ms && !close_event(e,h,END_CLEARED)) return;
   uint16_t threshold=e->tracker[EV_HEADWAY_LOW].open?e->tracker[EV_HEADWAY_LOW].record.threshold_ds:e->config.threshold_ds;
   observe(e,EV_HEADWAY_LOW,id,v.headway_ds<threshold,now,epoch);
  }
 } else {
  int side=slot-2;
  observe(e,EV_PCW_LEFT+side,id,(d[5]&2)!=0,now,epoch);
  observe(e,EV_PDZ_LEFT+side,id,(d[5]&4)!=0,now,epoch);
 }
}
void engine_tick(event_engine_t *e,uint64_t now,int64_t epoch) {
 (void)epoch;
 for(int c=0;c<EV_COUNT;c++) {
  event_tracker_t *t=&e->tracker[c]; if(!t->open) continue;
  int slot=0; for(int i=0;i<5;i++) if(ids[i]==t->record.source) slot=i;
  if(!fresh(e,slot,now)) close_event(e,t,END_DATA_LOST);
  else if(now-t->record.last_ms>t->gap_ms) close_event(e,t,END_CLEARED);
 }
}
void engine_flush(event_engine_t *e) { for(int c=0;c<EV_COUNT;c++) if(e->tracker[c].open || e->tracker[c].dirty) emit(e,&e->tracker[c]); }
