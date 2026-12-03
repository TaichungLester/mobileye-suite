#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define VEHICLE_NO_LEN 33

// 二代防夾 CAN (王班長定義)：29-bit 0x18FFA1D9、250 kbit/s、DLC 8、約 50 ms 一次。
// 廠商確認 byte、bit 皆從 1 起算。
#define AP_CAN_ID 0x18FFA1D9u
#define AP_FAULT_BYTE 0      // Byte 1
#define AP_FAULT_MASK 0x02   // Bit 2：1=任一鏡頭失效
#define AP_COUNTER_BYTE 6    // Byte 7
#define AP_COUNTER_MASK 0x0F // Bit 1~4：00~0F 循環
#define AP_STUCK_FRAMES 5    // counter 連續不變幀數 => 防夾程式停擺

// fault_bits：bit0 鏡頭失效、bit1 counter 停擺、bit4 防夾 CAN 過期（沿用轉譯器 16=過期）
#define AP_FB_CAMERA 1u
#define AP_FB_STUCK 2u
#define AP_FB_STALE 16u

typedef enum {
 EV_ANTIPINCH_FAULT,
 EV_COUNT, EV_STATE=64, EV_HEARTBEAT=65
} event_code_t;
typedef enum { END_NONE, END_CLEARED, END_DATA_LOST, END_MONITOR_DISABLED, END_REBOOT } end_reason_t;
typedef struct {
 uint64_t boot_id;
 uint64_t start_ms, last_ms, active_ms;
 int64_t start_epoch_ms, last_epoch_ms;
 uint32_t id, version, config_version;
 uint8_t code, reason, closed, time_valid;
 uint8_t can_valid_mask, fault_bits;
 uint8_t counter; // 最近一包 CAN Counter；有效性看 can_valid_mask
 uint32_t frames, counter_skips; // 開機後累計收包數、counter 跳號（掉包）次數
 uint32_t dropped_heartbeat, dropped_state, dropped_event, persistence_errors;
 uint32_t upload_interval_sec, heartbeat_interval_sec;
 char vehicle_no[VEHICLE_NO_LEN];
} event_record_t;
typedef struct {
 uint32_t merge_ms, stale_ms, config_version;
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
 uint8_t data[8];
 uint64_t received_ms;
 bool seen;
 int16_t last_counter; // -1 = 尚未收過
 uint8_t same_counter;
 uint32_t frames, counter_skips;
 uint64_t boot_id;
 uint32_t next_id;
 event_sink_t sink;
 void *context;
} event_engine_t;
const char *event_code_name(uint8_t code);
const char *event_end_name(uint8_t reason);
void engine_init(event_engine_t *e, uint64_t boot_id, const engine_config_t *config, event_sink_t sink, void *context);
void engine_feed(event_engine_t *e, uint32_t id, bool extended, const uint8_t *data, uint8_t dlc, uint64_t now_ms, int64_t epoch_ms);
void engine_tick(event_engine_t *e, uint64_t now_ms, int64_t epoch_ms);
void engine_flush(event_engine_t *e);
event_record_t engine_state(event_engine_t *e, uint8_t code, uint64_t now_ms, int64_t epoch_ms);
