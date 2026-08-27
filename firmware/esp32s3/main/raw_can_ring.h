#pragma once
#include <stddef.h>
#include "adas_types.h"
#include "esp_err.h"

esp_err_t raw_can_ring_init(size_t capacity);
void raw_can_ring_push(const mobileye_can_frame_t *frame);
size_t raw_can_ring_count(void);
size_t raw_can_ring_snapshot(mobileye_can_frame_t *out, size_t max_frames);
