#include "raw_can_ring.h"
#include <string.h>
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static mobileye_can_frame_t *s_frames;
static size_t s_capacity, s_head, s_count;
static SemaphoreHandle_t s_lock;

esp_err_t raw_can_ring_init(size_t capacity)
{
    s_frames = heap_caps_calloc(capacity, sizeof(*s_frames), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_frames) s_frames = heap_caps_calloc(capacity, sizeof(*s_frames), MALLOC_CAP_8BIT);
    if (!s_frames) return ESP_ERR_NO_MEM;
    s_capacity = capacity;
    s_lock = xSemaphoreCreateMutex();
    return s_lock ? ESP_OK : ESP_ERR_NO_MEM;
}

void raw_can_ring_push(const mobileye_can_frame_t *frame)
{
    if (!frame || !s_frames) return;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    s_frames[s_head] = *frame;
    s_head = (s_head + 1) % s_capacity;
    if (s_count < s_capacity) ++s_count;
    xSemaphoreGive(s_lock);
}

size_t raw_can_ring_count(void) { return s_count; }

size_t raw_can_ring_snapshot(mobileye_can_frame_t *out, size_t max_frames)
{
    if (!out || !s_frames) return 0;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    size_t n = s_count < max_frames ? s_count : max_frames;
    size_t first = (s_head + s_capacity - s_count) % s_capacity;
    if (s_count > n) first = (first + s_count - n) % s_capacity;
    for (size_t i = 0; i < n; ++i) out[i] = s_frames[(first + i) % s_capacity];
    xSemaphoreGive(s_lock);
    return n;
}
