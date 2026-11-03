#include "driving_engine.h"
#include <math.h>
#include <string.h>

void driving_reset(driving_engine_t *e) {
 driving_config_t cfg=e->config;driving_sink_t sink=e->sink;void *ctx=e->context;
 memset(e,0,sizeof(*e));e->config=cfg;e->sink=sink;e->context=ctx;
}
void driving_init(driving_engine_t *e,const driving_config_t *cfg,driving_sink_t sink,void *ctx) {
 memset(e,0,sizeof(*e));e->config=*cfg;e->sink=sink;e->context=ctx;
}
static void finish(driving_engine_t *e,driving_episode_t *p,uint8_t medium,uint8_t heavy) {
 if(p->confirmed&&e->sink)e->sink(p->severity==2?heavy:medium,p->start,p->epoch,e->context);
 memset(p,0,sizeof(*p));
}
static void observe(driving_engine_t *e,driving_episode_t *p,double value,double medium,double heavy,
 double release,uint32_t confirm_ms,uint8_t code_m,uint8_t code_h,uint64_t now,int64_t epoch,bool strict) {
 bool over=strict?value>medium:value>=medium;
 if(!p->candidate) {
  if(!over)return;
  p->candidate=true;p->start=now;p->epoch=epoch>0?epoch:0;p->severity=value>=heavy?2:1;
 }
 if(!p->confirmed) {
  if(!over){memset(p,0,sizeof(*p));return;}
  if(value>=heavy)p->severity=2;
  if(now-p->start>=confirm_ms)p->confirmed=true;
 }
 if(!p->confirmed)return;
 if(value>=heavy)p->severity=2;
 if(value<release) {
  if(!p->releasing){p->releasing=true;p->release_start=now;}
  if(now-p->release_start>=1000)finish(e,p,code_m,code_h);
 } else p->releasing=false;
}
static void finish_speed(driving_engine_t *e) {
 finish(e,&e->accel,EV_HARSH_ACCEL_M,EV_HARSH_ACCEL_H);
 finish(e,&e->decel,EV_HARSH_DECEL_M,EV_HARSH_DECEL_H);
 finish(e,&e->turn,EV_HARSH_TURN,EV_HARSH_TURN);
 e->samples=0;e->speed_seen=false;
}
void driving_tick(driving_engine_t *e,uint64_t now) {
 if(e->speed_seen&&(now<e->last_speed||now-e->last_speed>DRIVING_GAP_MS))finish_speed(e);
 if(e->gyro_seen&&(now<e->last_gyro||now-e->last_gyro>DRIVING_GAP_MS)) {
  finish(e,&e->turn,EV_HARSH_TURN,EV_HARSH_TURN);e->gyro_seen=false;
 }
}
static void speed(driving_engine_t *e,const uint8_t *d,uint8_t dlc,uint64_t now,int64_t epoch) {
 if(dlc!=8||!(d[1]&0x80)||d[2]==255){finish_speed(e);return;}
 if(e->speed_seen&&now<=e->last_speed)return; // duplicate/out-of-order timestamps are not new samples
 if(e->speed_seen) {
  double step=fabs((double)d[2]-e->speed)/3.6/((now-e->last_speed)/1000.0);
  // A >15m/s² single-step speed discontinuity is not a reliable comfort input.
  // Restart rather than letting one corrupt CAN sample dominate the regression.
  if(step>15.0){finish_speed(e);return;}
 }
 e->speed_seen=true;e->last_speed=now;e->speed=d[2];
 if(e->samples==DRIVING_WINDOW_CAPACITY) {
  // Unexpected high rate: restart the regression window instead of silently shrinking it.
  e->samples=0;
  finish(e,&e->accel,EV_HARSH_ACCEL_M,EV_HARSH_ACCEL_H);finish(e,&e->decel,EV_HARSH_DECEL_M,EV_HARSH_DECEL_H);
 }
 unsigned n=e->samples;e->times[n]=now;e->speeds[n]=d[2]/3.6;e->samples++;
 unsigned remove=0;while(remove<e->samples&&now-e->times[remove]>1000)remove++;
 if(remove) {
  e->samples-=remove;memmove(e->times,e->times+remove,e->samples*sizeof(e->times[0]));
  memmove(e->speeds,e->speeds+remove,e->samples*sizeof(e->speeds[0]));
 }
 n=e->samples;if(n<6||now-e->times[0]<800)return;
 double sx=0,sy=0,sxx=0,sxy=0;
 for(unsigned i=0;i<n;i++) {
  double x=(e->times[i]-e->times[0])/1000.0,y=e->speeds[i];sx+=x;sy+=y;sxx+=x*x;sxy+=x*y;
 }
 double den=n*sxx-sx*sx;if(den<=0)return;
 double a=(n*sxy-sx*sy)/den;
 observe(e,&e->accel,a,e->config.accel_medium_mps2,e->config.accel_heavy_mps2,.5,300,EV_HARSH_ACCEL_M,EV_HARSH_ACCEL_H,now,epoch,false);
 observe(e,&e->decel,-a,e->config.decel_medium_mps2,e->config.decel_heavy_mps2,.5,300,EV_HARSH_DECEL_M,EV_HARSH_DECEL_H,now,epoch,false);
}
static void gyro(driving_engine_t *e,const uint8_t *d,uint8_t dlc,uint64_t now,int64_t epoch) {
 if(!e->config.turn_axis_confirmed)return;
 if(e->gyro_seen&&now<=e->last_gyro)return;
 unsigned raw=dlc>=3?((unsigned)d[1]<<8)|d[2]:0x8000;
 int signed_raw=raw>=32768?(int)raw-65536:(int)raw;
 double rate=signed_raw*-.00875;
 if(dlc<7||dlc>8||!(d[0]&0x80)||raw==0x8000||fabs(rate)>180||!e->speed_seen||now<e->last_speed||now-e->last_speed>DRIVING_GAP_MS) {
  finish(e,&e->turn,EV_HARSH_TURN,EV_HARSH_TURN);e->gyro_seen=false;return;
 }
 e->last_gyro=now;e->gyro_seen=true;
 if(e->speed<e->config.turn_min_speed_kph) {
  observe(e,&e->turn,0,e->config.turn_threshold_mps2,INFINITY,e->config.turn_threshold_mps2*.5,500,
  EV_HARSH_TURN,EV_HARSH_TURN,now,epoch,true);return;
 }
 double lateral=fabs(e->speed/3.6*rate*0.017453292519943295);
 // Separate lower exit threshold avoids chatter around the 1.0 m/s² entry threshold.
 observe(e,&e->turn,lateral,e->config.turn_threshold_mps2,INFINITY,e->config.turn_threshold_mps2*.5,500,
 EV_HARSH_TURN,EV_HARSH_TURN,now,epoch,true);
}
void driving_feed(driving_engine_t *e,uint16_t id,const uint8_t *d,uint8_t dlc,uint64_t now,int64_t epoch) {
 if(!e->config.enabled)return;
 // Invalidate old state before ingesting a late frame, never bridge a CAN outage.
 driving_tick(e,now);
 if(id==0x760)speed(e,d,dlc,now,epoch);
 else if(id==0x703)gyro(e,d,dlc,now,epoch);
}
