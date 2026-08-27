#include "rule_engine.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static void emit(rule_event_cb_t cb, void *ctx, const char *code, bool active,
                 bool pulse, uint8_t speed, int v1, int v2,
                 const char *note, uint64_t now)
{
    if (!cb) return;
    rule_event_t e = { .active = active, .pulse = pulse, .speed_kph = speed,
                       .value1 = v1, .value2 = v2, .timestamp_ms = now };
    snprintf(e.code, sizeof(e.code), "%s", code);
    if (note) snprintf(e.note, sizeof(e.note), "%s", note);
    cb(&e, ctx);
}

static void transition(bool current, bool *previous, const char *code,
                       uint8_t speed, uint64_t now, rule_event_cb_t cb, void *ctx)
{
    if (current != *previous) {
        emit(cb, ctx, code, current, false, speed, 0, 0, NULL, now);
        *previous = current;
    }
}

static void transition_with_note(bool current, bool *previous, const char *code,
                                 const char *note, uint8_t speed, uint64_t now,
                                 rule_event_cb_t cb, void *ctx)
{
    if (current != *previous) {
        emit(cb, ctx, code, current, false, speed, 0, 0, note, now);
        *previous = current;
    }
}

static size_t recent_count(const uint64_t *times, size_t count,
                           uint64_t now, uint64_t window_ms)
{
    size_t n = 0;
    for (size_t i = 0; i < count; ++i)
        if (times[i] && now >= times[i] && now - times[i] <= window_ms) ++n;
    return n;
}

void rule_engine_init(rule_engine_t *e, rule_profile_t profile)
{
    memset(e, 0, sizeof(*e));
    e->profile = profile;
    e->hmw_normal_s = 1.4f;
    e->hmw_danger_s = 1.0f;
    e->hmw_normal_hold_ms = 5000;
    e->hmw_danger_hold_ms = 3000;
    e->accel_kph_per_s = 8;
    e->decel_kph_per_s = 10;
}

void rule_engine_process(rule_engine_t *e, const mobileye_state_t *s,
                         const mobileye_changes_t *ch, uint64_t now,
                         rule_event_cb_t cb, void *ctx)
{
    const uint8_t speed = s->speed_valid ? s->speed_kph : 0;

    if (ch->updated_700) {
        bool ldw = s->left_ldw || s->right_ldw;
        bool ldw_rising = ldw && !e->prev_ldw;
        bool fcw_rising = s->fcw && !e->prev_fcw;
        bool h3 = s->sound_type == 3;
        bool h3_rising = h3 && !e->prev_h3;

        if (ldw_rising) {
            e->last_ldw_ms = now;
            e->ldw_times[e->ldw_pos++ % 16] = now;
            if (!s->left_signal && !s->right_signal)
                e->no_signal_ldw_times[e->no_signal_pos++ % 16] = now;
        }

        if (s->headway_valid) {
            if (e->have_headway && fabsf(s->headway_s - e->prev_headway_s) >= 0.4f)
                e->last_hmw_spike_ms = now;
            e->prev_headway_s = s->headway_s;
            e->have_headway = true;
        }

        transition(h3, &e->prev_h3, "H3", speed, now, cb, ctx);
        transition(s->fcw && s->sound_type == 6, &e->prev_f4, "F4", speed, now, cb, ctx);
        transition(s->right_ldw && s->sound_type == 2, &e->prev_l3, "L3", speed, now, cb, ctx);
        transition(s->left_ldw && s->sound_type == 1, &e->prev_l4, "L4", speed, now, cb, ctx);
        transition(s->peds_fcw && s->sound_type == 6, &e->prev_u1, "U1", speed, now, cb, ctx);
        transition(s->sound_type == 5, &e->prev_u2, "U2", speed, now, cb, ctx);

        bool sys = s->failsafe || s->maintenance || !s->system_ok;
        if (sys != e->prev_sys) {
            const char *note = s->failsafe ? "LOW_VISIBILITY" :
                               s->maintenance ? "MAINTENANCE" :
                               (!s->system_ok ? "MOBILEYE_ERROR" : "RECOVERED");
            emit(cb, ctx, "SYS", sys, false, speed, s->error_code, 0, note, now);
            e->prev_sys = sys;
        }

        if (e->profile == RULE_PROFILE_V37A) {
            if (h3_rising && e->last_ldw_ms && now - e->last_ldw_ms <= 5000)
                emit(cb, ctx, "H2", true, true, speed, 0, 0, NULL, now);

            bool h4_condition = s->headway_valid && s->headway_s > 0 && s->headway_s <= e->hmw_normal_s;
            if (h4_condition && !e->h4_condition_since_ms) e->h4_condition_since_ms = now;
            if (!h4_condition) e->h4_condition_since_ms = 0;
            bool h4 = h4_condition && now - e->h4_condition_since_ms >= e->hmw_normal_hold_ms;
            if (h4 != e->h4_active) {
                emit(cb, ctx, "H4", h4, false, speed,
                     h4 ? (int)(e->hmw_normal_hold_ms / 1000) : 0, 0, NULL, now);
                e->h4_active = h4;
            }

            bool h5_condition = s->headway_valid && s->headway_s > 0 && s->headway_s <= e->hmw_danger_s;
            if (h5_condition && !e->h5_condition_since_ms) e->h5_condition_since_ms = now;
            if (!h5_condition) e->h5_condition_since_ms = 0;
            bool h5 = h5_condition && now - e->h5_condition_since_ms >= e->hmw_danger_hold_ms;
            if (h5 != e->h5_active) {
                emit(cb, ctx, "H5", h5, false, speed,
                     h5 ? (int)(e->hmw_danger_hold_ms / 1000) : 0, 0, NULL, now);
                e->h5_active = h5;
            }

            if (fcw_rising) {
                if (e->last_hmw_spike_ms && now - e->last_hmw_spike_ms <= 3000)
                    emit(cb, ctx, "F1", true, true, speed, 0, 0, NULL, now);
                if (e->last_ldw_ms && now - e->last_ldw_ms <= 5000)
                    emit(cb, ctx, "F2", true, true, speed, 0, 0, NULL, now);
            }
            bool f3 = s->fcw && s->headway_valid && s->headway_s > 0 && s->headway_s <= e->hmw_normal_s;
            transition(f3, &e->prev_f3, "F3", speed, now, cb, ctx);

            if (ldw_rising) {
                if (speed >= 20 && recent_count(e->ldw_times, 16, now, 60000) >= 5 &&
                    (!e->last_l1_ms || now - e->last_l1_ms >= 60000)) {
                    emit(cb, ctx, "L1", true, true, speed, 0, 0, NULL, now);
                    e->last_l1_ms = now;
                }
                if (!s->left_signal && !s->right_signal &&
                    recent_count(e->no_signal_ldw_times, 16, now, 120000) >= 3 &&
                    (!e->last_l2_ms || now - e->last_l2_ms >= 120000)) {
                    emit(cb, ctx, "L2", true, true, speed, 0, 0, NULL, now);
                    e->last_l2_ms = now;
                }
            }
        }
        e->prev_ldw = ldw;
        e->prev_fcw = s->fcw;
    }

    static const char *side_codes[3][2] = {{"B1", "B2"}, {"B3", "B4"}, {"B5", "B6"}};
    static const char *side_notes[3] = {"LEFT_CAMERA", "RIGHT_CAMERA", "FRONT_MOIS_CAMERA"};
    for (int i = 0; i < 3; ++i) {
        if (!ch->updated_side[i]) continue;
        transition_with_note(s->side_peds_fcw[i], &e->prev_b[i * 2], side_codes[i][0],
                             side_notes[i], speed, now, cb, ctx);
        transition_with_note(s->side_peds_dz[i], &e->prev_b[i * 2 + 1], side_codes[i][1],
                             side_notes[i], speed, now, cb, ctx);
    }

    if (e->profile == RULE_PROFILE_V37A && ch->updated_760 && s->speed_valid) {
        if (!e->speed_baseline_ms) {
            e->speed_baseline_ms = now;
            e->speed_baseline = speed;
        } else if (now - e->speed_baseline_ms >= 1000) {
            int delta = (int)speed - (int)e->speed_baseline;
            uint64_t elapsed = now - e->speed_baseline_ms;
            if ((int64_t)delta * 1000 >= (int64_t)e->accel_kph_per_s * (int64_t)elapsed)
                emit(cb, ctx, "S1", true, true, speed, e->speed_baseline, speed, NULL, now);
            if ((int64_t)(-delta) * 1000 >= (int64_t)e->decel_kph_per_s * (int64_t)elapsed)
                emit(cb, ctx, "S2", true, true, speed, e->speed_baseline, speed, NULL, now);
            e->speed_baseline = speed;
            e->speed_baseline_ms = now;
        }
    }
}
