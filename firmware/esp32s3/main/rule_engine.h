#pragma once
#include "adas_types.h"

typedef struct {
    rule_profile_t profile;
    float hmw_normal_s;
    float hmw_danger_s;
    uint32_t hmw_normal_hold_ms;
    uint32_t hmw_danger_hold_ms;
    uint8_t accel_kph_per_s;
    uint8_t decel_kph_per_s;
    bool prev_h3, prev_f4, prev_l3, prev_l4, prev_u1, prev_u2;
    bool prev_b[6], prev_fcw, prev_ldw, prev_f3, prev_sys;
    bool h4_active, h5_active;
    uint64_t h4_condition_since_ms, h5_condition_since_ms;
    uint64_t last_ldw_ms, last_hmw_spike_ms;
    float prev_headway_s;
    bool have_headway;
    uint8_t speed_baseline;
    uint64_t speed_baseline_ms;
    uint64_t ldw_times[16], no_signal_ldw_times[16];
    size_t ldw_pos, no_signal_pos;
    uint64_t last_l1_ms, last_l2_ms;
} rule_engine_t;

void rule_engine_init(rule_engine_t *engine, rule_profile_t profile);
void rule_engine_process(rule_engine_t *engine,
                         const mobileye_state_t *state,
                         const mobileye_changes_t *changes,
                         uint64_t now_ms,
                         rule_event_cb_t callback,
                         void *callback_ctx);
