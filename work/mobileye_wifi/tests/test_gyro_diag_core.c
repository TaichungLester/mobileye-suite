#include "../main/gyro_diag_core.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 gyro_diag_core_t s={0};gyro_diag_sample_t r;uint8_t car[8]={2,0x86,40};
 assert(!gyro_diag_core_feed(&s,0x760,car,8,900,1000900,&r));
 uint8_t d[8]={0x88,0xFF,0x9C,1,2,3,4}; // signed -100, +0.875 deg/s
 assert(gyro_diag_core_feed(&s,0x703,d,7,1000,1001000,&r));
 assert(s.valid==1&&s.last_raw==-100&&r.car_age==100&&r.car0==2&&r.speed==40);
 d[0]=0x84;d[1]=0;d[2]=100;
 assert(gyro_diag_core_feed(&s,0x703,d,7,1167,0,&r));assert(s.valid==2&&s.min_raw==-100&&s.max_raw==100);
 d[1]=0x80;d[2]=0;
 gyro_diag_core_feed(&s,0x703,d,7,1334,0,&r);assert(s.invalid_raw==1&&s.valid==2);
 d[0]=4;gyro_diag_core_feed(&s,0x703,d,7,1501,0,&r);assert(s.unavailable==1);
 gyro_diag_core_feed(&s,0x703,d,2,1668,0,&r);assert(s.short_frames==1&&s.frames==5&&s.gaps==4&&s.min_gap==167&&s.max_gap==167);
 assert(!gyro_diag_core_feed(&s,0x123,d,8,2000,0,&r));
 s=(gyro_diag_core_t){0};d[0]=0x80;d[1]=0;d[2]=0;
 gyro_diag_core_feed(&s,0x703,d,7,0,0,&r);assert(s.have_frame&&s.valid==1&&r.car_age==UINT32_MAX);
 gyro_diag_core_feed(&s,0x703,d,8,100,0,&r);assert(s.gaps==1&&s.min_gap==100);
 puts("gyro diagnostic core tests passed");return 0;
}
