#include "../main/driving_engine.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
static unsigned found[256],total;
static uint64_t starts[256];
static int64_t epochs[256];
static void sink(uint8_t code,uint64_t t,int64_t epoch,void *ctx) {
 (void)ctx;found[code]++;total++;starts[code]=t;epochs[code]=epoch;
}
static void reset(driving_engine_t *e,bool turn) {
 memset(found,0,sizeof(found));total=0;driving_config_t c=driving_defaults();c.turn_axis_confirmed=turn;
 driving_init(e,&c,sink,NULL);
}
static void speed(driving_engine_t *e,uint64_t t,int s) {
 uint8_t d[8]={0};d[1]=0x80;d[2]=(uint8_t)s;driving_feed(e,0x760,d,8,t,1000000+(int64_t)t);
}
static void gyro(driving_engine_t *e,uint64_t t,int raw) {
 uint8_t d[7]={0x88};d[1]=(uint8_t)((unsigned)raw>>8);d[2]=(uint8_t)raw;
 driving_feed(e,0x703,d,7,t,1000000+(int64_t)t);
}
static void ramp(driving_engine_t *e,uint64_t begin,uint64_t duration,double v0,double a) {
 for(uint64_t t=0;t<=duration;t+=100)speed(e,begin+t,(int)round(v0+a*(t/1000.0)*3.6));
}
static void flush(driving_engine_t *e,uint64_t t){driving_tick(e,t+301);}
int main(void) {
 driving_engine_t e;
 reset(&e,false);ramp(&e,0,4000,20,2);flush(&e,4000);
 assert(found[EV_HARSH_ACCEL_M]==1&&total==1&&starts[EV_HARSH_ACCEL_M]>=800);
 reset(&e,false);ramp(&e,0,4000,20,3.5);flush(&e,4000);assert(found[EV_HARSH_ACCEL_H]==1&&total==1);
 reset(&e,false);ramp(&e,0,4000,80,-2.5);flush(&e,4000);assert(found[EV_HARSH_DECEL_M]==1&&total==1);
 reset(&e,false);ramp(&e,0,4000,100,-4);flush(&e,4000);assert(found[EV_HARSH_DECEL_H]==1&&total==1);
 reset(&e,false);ramp(&e,0,2000,20,2);ramp(&e,2100,2000,35.12,4);flush(&e,4100);
 assert(found[EV_HARSH_ACCEL_H]==1&&found[EV_HARSH_ACCEL_M]==0&&total==1);
 reset(&e,false);ramp(&e,0,5000,30,.3);flush(&e,5000);assert(total==0);
 // Variable 66/100ms intervals: slope uses actual arrival time, not sample index.
 reset(&e,false);uint64_t now=0;
 for(unsigned i=0;i<50;i++){speed(&e,now,(int)round(20+2.0*(now/1000.0)*3.6));now+=i%2?66:100;}
 flush(&e,now);assert(found[EV_HARSH_ACCEL_M]==1&&total==1);
 // A gap resets regression; a speed jump across an outage must not trigger.
 reset(&e,false);ramp(&e,0,1000,20,0);ramp(&e,2000,1000,60,0);flush(&e,3000);assert(total==0);
 reset(&e,false);ramp(&e,0,1000,30,0);speed(&e,1100,130);ramp(&e,1200,2000,30,0);flush(&e,3200);assert(total==0);
 reset(&e,false);for(unsigned i=0;i<30;i++){speed(&e,i*100,40);gyro(&e,i*100,-1200);}flush(&e,3000);assert(total==0);
 // 36 km/h * 8.75deg/s = 1.527m/s², valid for either sign.
 for(int direction=-1;direction<=1;direction+=2) {
  reset(&e,true);for(unsigned i=0;i<20;i++){speed(&e,i*100,36);gyro(&e,i*100,direction*1000);}
  flush(&e,1900);assert(found[EV_HARSH_TURN]==1&&total==1&&epochs[EV_HARSH_TURN]==1000000);
 }
 reset(&e,true);for(unsigned i=0;i<20;i++){speed(&e,i*100,9);gyro(&e,i*100,2000);}flush(&e,1900);assert(total==0);
 reset(&e,true);for(unsigned i=0;i<20;i++){speed(&e,i*100,36);gyro(&e,i*100,500);}flush(&e,1900);assert(total==0);
 reset(&e,true);for(unsigned i=0;i<5;i++){speed(&e,i*100,36);gyro(&e,i*100,1000);}flush(&e,400);assert(total==0);
 // No valid vehicle speed means no turn, even when raw gyro is available.
 reset(&e,true);for(unsigned i=0;i<10;i++)gyro(&e,i*100,1000);flush(&e,1000);assert(total==0);
 // 300ms is accepted; 301ms ends the episode, without inventing missing duration.
 reset(&e,true);for(unsigned i=0;i<3;i++){speed(&e,i*300,36);gyro(&e,i*300,1000);}driving_tick(&e,900);assert(total==0);
 driving_tick(&e,901);assert(total==1);
 // Invalid gyro raw cannot create an event.
 reset(&e,true);for(unsigned i=0;i<15;i++){speed(&e,i*100,36);gyro(&e,i*100,-32768);}flush(&e,1400);assert(total==0);
 // Disconnect/config reset abandons an episode; it cannot leak into the next window.
 reset(&e,true);for(unsigned i=0;i<10;i++){speed(&e,i*100,36);gyro(&e,i*100,1000);}driving_reset(&e);flush(&e,1500);assert(total==0);
 // Normal release emits once, and a later independent turn is another event.
 reset(&e,true);for(unsigned i=0;i<45;i++){speed(&e,i*100,36);gyro(&e,i*100,i<15||i>=30?1000:0);}flush(&e,4400);assert(total==2);
 // Zero or missing calibration time stays null for the event's beginning.
 reset(&e,true);uint8_t s[8]={0,128,36},g[7]={128,3,232};
 for(unsigned i=0;i<15;i++){driving_feed(&e,0x760,s,8,i*100,0);driving_feed(&e,0x703,g,7,i*100,0);}flush(&e,1400);assert(total==1&&epochs[EV_HARSH_TURN]==0);
 puts("PASS driving slopes / severity upgrade once / turn absolute >threshold / validity / gaps / resets / timestamps");return 0;
}
