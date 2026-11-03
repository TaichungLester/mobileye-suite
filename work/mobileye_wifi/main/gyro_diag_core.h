#pragma once
#include <stdint.h>
#include <stdbool.h>
#include <string.h>
#define GYRO_DIAG_CAPACITY 384
typedef struct {
 uint64_t mono;
 int64_t epoch;
 uint32_t car_age;
 uint8_t dlc,raw[8],car0,car1,speed;
} gyro_diag_sample_t;
typedef struct {
 uint64_t frames,valid,unavailable,invalid_raw,short_frames,last,min_gap,max_gap,gap_sum,gaps;
 int16_t last_raw,min_raw,max_raw;
 bool have_frame,have_valid,car_seen;
 uint64_t car_time;
 uint8_t car0,car1,speed;
} gyro_diag_core_t;
static inline int16_t gyro_diag_raw(const uint8_t *d) {
 uint16_t u=((uint16_t)d[1]<<8)|d[2];
 return (int16_t)(u>=32768?(int32_t)u-65536:u);
}
static inline bool gyro_diag_core_feed(gyro_diag_core_t *s,uint16_t id,const uint8_t *d,uint8_t dlc,uint64_t now,int64_t epoch,gyro_diag_sample_t *r) {
 if(id==0x760) {
  if(dlc>=3&&dlc<=8) {s->car_seen=true;s->car_time=now;s->car0=d[0];s->car1=d[1];s->speed=d[2];}
  return false;
 }
 if(id!=0x703)return false;
 if(s->have_frame&&now>=s->last) {
  uint64_t gap=now-s->last;if(!s->gaps||gap<s->min_gap)s->min_gap=gap;
  if(gap>s->max_gap)s->max_gap=gap;
  s->gap_sum+=gap;s->gaps++;
 }
 s->have_frame=true;s->last=now;s->frames++;
 memset(r,0,sizeof(*r));r->mono=now;r->epoch=epoch;r->dlc=dlc;
 memcpy(r->raw,d,dlc<=8?dlc:8);
 uint64_t age=s->car_seen&&now>=s->car_time?now-s->car_time:UINT32_MAX;
 r->car_age=age>UINT32_MAX?UINT32_MAX:(uint32_t)age;
 r->car0=s->car0;r->car1=s->car1;r->speed=s->speed;
 if(dlc<7||dlc>8){s->short_frames++;return true;}
 if(!(d[0]&0x80)){s->unavailable++;return true;}
 int16_t raw=gyro_diag_raw(d);
 if(raw==INT16_MIN){s->invalid_raw++;return true;}
 if(!s->have_valid||raw<s->min_raw)s->min_raw=raw;
 if(!s->have_valid||raw>s->max_raw)s->max_raw=raw;
 s->last_raw=raw;s->have_valid=true;s->valid++;return true;
}
