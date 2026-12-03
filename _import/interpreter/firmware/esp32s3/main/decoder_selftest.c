#include "decoder_selftest.h"
#include <assert.h>
#include <math.h>
#include <stdbool.h>
#include <string.h>
#include "adas_types.h"
#include "mobileye_decoder.h"
#include "rule_engine.h"
#include "esp_log.h"

typedef struct { bool h3, f4, b1, b6, h4; } seen_t;

static void collect(const rule_event_t *e, void *ctx)
{
    if (!e->active) return;
    seen_t *s = ctx;
    if (!strcmp(e->code, "H3")) s->h3 = true;
    if (!strcmp(e->code, "F4")) s->f4 = true;
    if (!strcmp(e->code, "B1")) s->b1 = true;
    if (!strcmp(e->code, "B6")) s->b6 = true;
    if (!strcmp(e->code, "H4")) s->h4 = true;
}

static void feed(rule_engine_t *rules, mobileye_state_t *state, seen_t *seen,
                 uint32_t id, uint64_t ms, const uint8_t data[8])
{
    mobileye_can_frame_t f = {.id = id, .dlc = 8, .timestamp_ms = ms};
    memcpy(f.data, data, 8);
    mobileye_changes_t changes;
    assert(mobileye_decode(&f, state, &changes));
    rule_engine_process(rules, state, &changes, ms, collect, seen);
}

void decoder_selftest_run(void)
{
    rule_engine_t rules;
    rule_engine_init(&rules, RULE_PROFILE_V37A);
    mobileye_state_t state = {0};
    seen_t seen = {0};
    const uint8_t speed[8] = {0, 0x80, 50, 0, 0, 0, 0, 0};
    const uint8_t hmw[8] = {3, 0, 0x19, 1, 0, 0, 0, 0};
    const uint8_t fcw[8] = {6, 0, 0x19, 1, 0x08, 0, 0, 0};
    const uint8_t clear[8] = {0, 0, 0, 1, 0, 0, 0, 0};
    const uint8_t b1[8] = {6, 0, 0, 1, 1, 0x06, 0, 0};
    const uint8_t b6[8] = {0, 0, 0, 1, 1, 0x04, 0, 0};
    feed(&rules, &state, &seen, 0x760, 100, speed);
    feed(&rules, &state, &seen, 0x700, 200, hmw);
    assert(state.speed_valid && state.speed_kph == 50);
    assert(state.headway_valid && fabsf(state.headway_s - 1.2f) < 0.01f);
    feed(&rules, &state, &seen, 0x700, 5300, hmw);
    feed(&rules, &state, &seen, 0x700, 5400, fcw);
    feed(&rules, &state, &seen, 0x700, 5500, clear);
    feed(&rules, &state, &seen, 0x610, 5600, b1);
    feed(&rules, &state, &seen, 0x630, 5700, b6);
    assert(seen.h3 && seen.h4 && seen.f4 && seen.b1 && seen.b6);
    ESP_LOGI("decoder_test", "PASS: 0x700/0x760/0x610/0x630 and AT35 rules");
}
