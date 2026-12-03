#pragma once
#include "event_engine.h"
#define DRIVING_WINDOW_CAPACITY 64
#define DRIVING_GAP_MS 300
typedef struct {
 uint32_t schema,version;
 float accel_medium_mps2,accel_heavy_mps2,decel_medium_mps2,decel_heavy_mps2,turn_threshold_mps2;
 uint32_t turn_min_speed_kph;
 bool enabled,turn_axis_confirmed;
} driving_config_t;
static inline driving_config_t driving_defaults(void) {
 return (driving_config_t){.schema=1,.accel_medium_mps2=1.5f,.accel_heavy_mps2=2.5f,
 .decel_medium_mps2=2.0f,.decel_heavy_mps2=3.0f,.turn_threshold_mps2=1.0f,.turn_min_speed_kph=10,.enabled=true};
}
typedef void (*driving_sink_t)(uint8_t code,uint64_t start_ms,int64_t start_epoch,void *context);
typedef struct {
 bool candidate,confirmed,releasing;
 uint64_t start,release_start;
 int64_t epoch;
 unsigned severity;
} driving_episode_t;
typedef struct {
 driving_config_t config;
 uint64_t times[DRIVING_WINDOW_CAPACITY],last_speed,last_gyro;
 double speeds[DRIVING_WINDOW_CAPACITY];
 unsigned samples;
 bool speed_seen,gyro_seen;
 uint8_t speed;
 driving_episode_t accel,decel,turn;
 driving_sink_t sink;
 void *context;
} driving_engine_t;
void driving_init(driving_engine_t *,const driving_config_t *,driving_sink_t,void *);
void driving_reset(driving_engine_t *);
void driving_feed(driving_engine_t *,uint16_t,const uint8_t *,uint8_t,uint64_t,int64_t);
void driving_tick(driving_engine_t *,uint64_t);
