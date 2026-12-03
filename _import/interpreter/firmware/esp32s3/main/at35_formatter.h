#pragma once
#include "adas_types.h"

int at35_format_event(const rule_event_t *event, char *out, size_t out_size);
int at35_format_idle(uint8_t speed_kph, char *out, size_t out_size);
