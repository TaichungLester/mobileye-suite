#include "../main/event_engine.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static event_record_t output[256];
static unsigned count;
static bool sink(const event_record_t *r,void *ctx) {(void)ctx;assert(count<256);output[count++]=*r;return true;}
static event_engine_t e;
static uint8_t d[8];
static void reset(void) {
 engine_config_t c={3000,500,1500,1,14,(1u<<EV_COUNT)-1};
 engine_init(&e,42,&c,sink,NULL);count=0;memset(d,0,8);d[3]=1;
}
static void feed(unsigned id,unsigned ms) {engine_feed(&e,(uint16_t)id,d,8,ms,0);}
int main(void) {
 reset();event_record_t state=engine_state(&e,EV_STATE,0,0);
 assert(!(state.can_valid_mask&1));
 d[2]=1;feed(0x700,100);state=engine_state(&e,EV_STATE,100,0);
 assert((state.can_valid_mask&1)&&state.front_vehicle_detected&&!state.headway_valid);
 assert(!e.tracker[EV_HEADWAY_LOW].open);
 d[2]=(30<<1)|1;feed(0x700,200);state=engine_state(&e,EV_STATE,200,0);
 assert(state.front_vehicle_detected&&state.headway_valid&&state.headway_ds==30);
 d[2]=0;feed(0x700,300);state=engine_state(&e,EV_STATE,300,0);
 assert((state.can_valid_mask&1)&&!state.front_vehicle_detected&&!state.headway_valid);
 d[2]=1;feed(0x700,400);state=engine_state(&e,EV_STATE,1901,0);
 assert(!(state.can_valid_mask&1)&&!state.front_vehicle_detected);
 puts("PASS CIPV flag independent of numeric headway / no target / stale CAN");
 reset();strcpy(e.config.vehicle_no,"OLD-1");d[4]=8;feed(0x700,100);
 strcpy(e.config.vehicle_no,"NEW-2");feed(0x700,200);engine_flush(&e);
 assert(!strcmp(output[0].vehicle_no,"OLD-1"));
 assert(!strcmp(engine_state(&e,EV_HEARTBEAT,250,0).vehicle_no,"NEW-2"));
 engine_tick(&e,4000,0);feed(0x700,4100);assert(!strcmp(e.tracker[EV_FCW].record.vehicle_no,"NEW-2"));
 reset();d[5]=4;feed(0x630,100);feed(0x630,600);
 assert(e.tracker[EV_PDZ_FRONT].record.id==1);
 assert(e.tracker[EV_PDZ_FRONT].record.active_ms==500);
 feed(0x630,1101);assert(count==1&&output[0].closed);
 assert(e.tracker[EV_PDZ_FRONT].record.id==2);
 assert(output[0].source==0x630&&output[0].last_ms==600);
 engine_tick(&e,1602,0);assert(count==2&&output[1].reason==END_CLEARED);
 puts("PASS PDZ 500ms inclusive / 501ms new / MOIS 0x630");

 reset();d[5]=4;feed(0x610,100);feed(0x620,100);feed(0x630,100);
 assert(e.tracker[EV_PDZ_LEFT].open&&e.tracker[EV_PDZ_RIGHT].open&&e.tracker[EV_PDZ_FRONT].open);
 assert(e.tracker[EV_PDZ_LEFT].record.id!=e.tracker[EV_PDZ_RIGHT].record.id);
 puts("PASS three independent camera sources");

 reset();d[4]=14;d[5]=2;feed(0x700,100);
 assert(e.tracker[EV_FCW].open&&e.tracker[EV_PCW].open&&e.tracker[EV_LDW_LEFT].open&&e.tracker[EV_LDW_RIGHT].open);
 puts("PASS alarm flags independent of sound type / simultaneous alarms");

 reset();d[0]=6;d[4]=8;feed(0x700,100);d[0]=0;d[4]=0;
 for(unsigned t=200;t<=3000;t+=100) feed(0x700,t);
 d[0]=6;d[4]=8;feed(0x700,3100);assert(e.tracker[EV_FCW].record.id==1);
 d[0]=0;d[4]=0;for(unsigned t=3200;t<=6100;t+=100) feed(0x700,t);
 d[0]=6;d[4]=8;feed(0x700,6101);assert(count==1&&output[0].code==EV_FCW);
 assert(e.tracker[EV_FCW].record.id==2);
 puts("PASS general event 3000ms inclusive / 3001ms new");

 reset();d[2]=(13<<1)|1;feed(0x700,100);
 assert(!e.tracker[EV_HEADWAY_LOW].open&&!e.tracker[EV_HMW].open);
 e.config.threshold_ds=12;feed(0x700,200);
 assert(!e.tracker[EV_HEADWAY_LOW].open);
 d[2]=(15<<1)|1;for(unsigned t=300;t<=3100;t+=100) feed(0x700,t);
 d[2]=(13<<1)|1;feed(0x700,3201);
 assert(!e.tracker[EV_HEADWAY_LOW].open&&count==0);
 d[2]=(11<<1)|1;feed(0x700,3300);assert(!e.tracker[EV_HEADWAY_LOW].open);
 event_record_t hw_state=engine_state(&e,EV_STATE,3300,0);
 assert(hw_state.headway_valid&&hw_state.headway_ds==11&&hw_state.front_vehicle_detected);
 d[0]=3;feed(0x700,3350);assert(e.tracker[EV_HMW].open&&!e.tracker[EV_HEADWAY_LOW].open);
 d[2]=1;feed(0x700,3400);assert(!e.tracker[EV_HEADWAY_LOW].open);
 puts("PASS HEADWAY_LOW retired despite enabled mask / numeric sample preserved / native HMW retained");

 reset();d[0]=6;d[4]=8;feed(0x700,100);
 engine_tick(&e,1601,0);assert(count==1&&output[0].reason==END_DATA_LOST);
 feed(0x700,2000);assert(e.tracker[EV_FCW].record.id==2);
 puts("PASS CAN outage never extends existing episode");

 reset();d[0]=6;d[4]=8;feed(0x700,100);
 engine_feed(&e,0x700,d,8,200,1800000000000LL);engine_flush(&e);
 assert(count==1&&!output[0].time_valid&&output[0].start_epoch_ms==0);
 e.config.enabled_mask&=~(1u<<EV_FCW);feed(0x700,300);
 assert(count==2&&output[1].reason==END_MONITOR_DISABLED);
 puts("PASS uncalibrated event remains uncalibrated / monitoring disable");

 reset();d[1]=0x80;d[2]=40;feed(0x760,100);
 event_record_t r=engine_state(&e,EV_STATE,100,0);assert(r.speed_valid&&r.speed_kph==40);
 d[2]=255;feed(0x760,200);r=engine_state(&e,EV_STATE,200,0);assert(!r.speed_valid);
 d[5]=4;engine_feed(&e,0x630,d,7,300,0);assert(!e.tracker[EV_PDZ_FRONT].open);
 puts("PASS speed availability / invalid 255 / DLC filtering");
 printf("ALL ENGINE TESTS PASSED (record size %zu bytes)\n",sizeof(event_record_t));
 return 0;
}
