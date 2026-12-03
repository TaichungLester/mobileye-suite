#include "at35_formatter.h"
#include <stdio.h>
#include <string.h>

int at35_format_event(const rule_event_t *e, char *out, size_t n)
{
    if (!e || !out || n == 0 || !e->active) return 0;
    if (!strcmp(e->code, "H4") || !strcmp(e->code, "H5"))
        return snprintf(out, n, "$%s,%u,%d#\r\n", e->code, e->speed_kph, e->value1);
    if (!strcmp(e->code, "S1") || !strcmp(e->code, "S2"))
        return snprintf(out, n, "$%s,%d,%d#\r\n", e->code, e->value1, e->value2);
    if (!strcmp(e->code, "SYS") && e->value1 > 0)
        return snprintf(out, n, "$SYS,%u,%02X#\r\n", e->speed_kph,
                        (unsigned)e->value1);
    if (!strcmp(e->code, "SYS") && e->note[0])
        return snprintf(out, n, "$SYS,%u,%s#\r\n", e->speed_kph, e->note);
    return snprintf(out, n, "$%s,%u#\r\n", e->code, e->speed_kph);
}

int at35_format_idle(uint8_t speed, char *out, size_t n)
{
    return snprintf(out, n, "$SYS,%u,#\r\n", speed);
}
