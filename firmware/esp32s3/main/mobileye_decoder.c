#include "mobileye_decoder.h"
#include <string.h>

static int side_index(uint32_t id)
{
    if (id == 0x610) return 0;
    if (id == 0x620) return 1;
    if (id == 0x630) return 2;
    return -1;
}

bool mobileye_decode(const mobileye_can_frame_t *f,
                     mobileye_state_t *s,
                     mobileye_changes_t *c)
{
    memset(c, 0, sizeof(*c));
    if (!f || !s || f->dlc < 8) return false;

    if (f->id == 0x700) {
        s->sound_type = f->data[0] & 0x07;
        s->headway_valid = (f->data[2] & 0x01) != 0;
        s->headway_s = s->headway_valid ? (float)(f->data[2] >> 1) * 0.1f : 0.0f;
        s->system_ok = (f->data[3] & 0x01) != 0;
        s->error_code = f->data[3] >> 1;
        s->failsafe = (f->data[4] & 0x80) != 0;
        s->maintenance = (f->data[4] & 0x40) != 0;
        s->fcw = (f->data[4] & 0x08) != 0;
        s->right_ldw = (f->data[4] & 0x04) != 0;
        s->left_ldw = (f->data[4] & 0x02) != 0;
        // EyeCAN/ME6 payloads use bit 2 for pedestrian-in-danger-zone and
        // bit 1 for pedestrian FCW. FCW frames commonly carry both bits.
        s->peds_fcw = (f->data[5] & 0x02) != 0;
        s->peds_dz = (f->data[5] & 0x04) != 0 && !s->peds_fcw;
        s->last_700_ms = f->timestamp_ms;
        c->updated_700 = true;
        return true;
    }

    if (f->id == 0x760) {
        s->left_signal = (f->data[0] & 0x02) != 0;
        s->right_signal = (f->data[0] & 0x04) != 0;
        s->speed_valid = (f->data[1] & 0x80) != 0;
        if (s->speed_valid) s->speed_kph = f->data[2];
        s->last_760_ms = f->timestamp_ms;
        c->updated_760 = true;
        return true;
    }

    int idx = side_index(f->id);
    if (idx >= 0) {
        s->side_peds_fcw[idx] = (f->data[5] & 0x02) != 0;
        s->side_peds_dz[idx] = (f->data[5] & 0x04) != 0 &&
                               !s->side_peds_fcw[idx];
        c->updated_side[idx] = true;
        return true;
    }
    return false;
}
