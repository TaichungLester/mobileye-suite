#pragma once
#include "adas_types.h"

bool mobileye_decode(const mobileye_can_frame_t *frame,
                     mobileye_state_t *state,
                     mobileye_changes_t *changes);
