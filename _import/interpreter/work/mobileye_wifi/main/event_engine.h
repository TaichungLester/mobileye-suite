#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define VEHICLE_NO_LEN 33

typedef enum {
 EV_HMW, EV_HEADWAY_LOW, EV_FCW, EV_UFCW, EV_LDW_LEFT, EV_LDW_RIGHT,
 EV_PCW, EV_PCW_LEFT, EV_PCW_RIGHT, EV_PCW_FRONT,
 EV_PDZ_LEFT, EV_PDZ_RIGHT, EV_PDZ_FRONT, EV_DEVICE_FAULT,
 EV_COUNT, EV_STATE=64, EV_HEARTBEAT=65,
 // Separate values preserve EV_COUNT, old enabled_mask and saved configuration.
 EV_HARSH_ACCEL_M=66, EV_HARSH_ACCEL_H, EV_HARSH_DECEL_M, EV_HARSH_DECEL_H, EV_HARSH_TURN
} event_code_t;
typedef enum { END_NONE, END_CLEARED, END_DATA_LOST, END_MONITOR_DISABLED, END_REBOOT } end_reason_t;
typedef struct {
 uint64_t boot_id;
 uint64_t start_ms, last_ms, active_ms;
 int64_t start_epoch_ms, last_epoch_ms;
 uint32_t id, version, config_version;
 uint16_t source, threshold_ds, speed_kph, headway_ds, min_headway_ds;
 uint8_t code, reason, closed, speed_valid, headway_valid, time_valid;
 uint8_t can_valid_mask, fault_bits;
 uint32_t dropped_heartbeat, dropped_state, dropped_event, persistence_errors;
 uint32_t upload_interval_sec, heartbeat_interval_sec;
 char vehicle_no[VEHICLE_NO_LEN];
 uint8_t front_vehicle_detected; // 0x700 byte 2 bit 0; validity is can_valid_mask bit 0.
 uint8_t mobileye_error_code; // 0x700 byte 3 bits 7..1; stale indicated by mask bit 0.
} event_record_t;
typedef struct {
 uint32_t merge_ms, pdz_merge_ms, stale_ms, config_version;
 uint16_t threshold_ds;
 uint32_t enabled_mask;
 char vehicle_no[VEHICLE_NO_LEN];
} engine_config_t;
typedef bool (*event_sink_t)(const event_record_t *record, void *context);
typedef struct {
 event_record_t record;
 uint64_t last_observed_ms;
 uint32_t gap_ms;
 bool open, last_positive, dirty;
} event_tracker_t;
typedef struct {
 engine_config_t config;
 event_tracker_t tracker[EV_COUNT];
 uint8_t data[5][8];
 uint64_t received_ms[5];
 uint8_t seen_mask;
 uint64_t boot_id;
 uint32_t next_id;
 event_sink_t sink;
 void *context;
} event_engine_t;
const char *event_code_name(uint8_t code);
const char *event_end_name(uint8_t reason);
void engine_init(event_engine_t *e, uint64_t boot_id, const engine_config_t *config, event_sink_t sink, void *context);
void engine_feed(event_engine_t *e, uint16_t id, const uint8_t *data, uint8_t dlc, uint64_t now_ms, int64_t epoch_ms);
void engine_tick(event_engine_t *e, uint64_t now_ms, int64_t epoch_ms);
void engine_flush(event_engine_t *e);
event_record_t engine_state(event_engine_t *e, uint8_t code, uint64_t now_ms, int64_t epoch_ms);
