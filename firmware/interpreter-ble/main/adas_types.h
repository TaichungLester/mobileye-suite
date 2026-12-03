#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

typedef enum {
    RULE_PROFILE_V1 = 1,
    RULE_PROFILE_V37A = 2,
} rule_profile_t;

typedef struct {
    uint32_t id;
    uint8_t dlc;
    uint8_t data[8];
    uint64_t timestamp_ms;
} mobileye_can_frame_t;

typedef struct {
    uint8_t speed_kph;
    bool speed_valid;
    bool left_signal;
    bool right_signal;
    uint8_t sound_type;
    float headway_s;
    bool headway_valid;
    bool fcw;
    bool left_ldw;
    bool right_ldw;
    bool peds_fcw;
    bool peds_dz;
    bool maintenance;
    bool failsafe;
    bool system_ok;
    uint8_t error_code;
    bool side_peds_fcw[3]; /* 0x610, 0x620, 0x630 */
    bool side_peds_dz[3];
    uint64_t last_700_ms;
    uint64_t last_760_ms;
} mobileye_state_t;

typedef struct {
    bool updated_700;
    bool updated_760;
    bool updated_side[3];
} mobileye_changes_t;

typedef struct {
    char code[5];
    bool active;
    bool pulse;
    uint8_t speed_kph;
    int value1;
    int value2;
    char note[40];
    uint64_t timestamp_ms;
} rule_event_t;

typedef void (*rule_event_cb_t)(const rule_event_t *event, void *ctx);
