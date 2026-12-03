#include "event_log.h"
#include <ctype.h>
#include <dirent.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <time.h>
#include "esp_log.h"
#include "esp_check.h"
#include "esp_vfs_fat.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "wear_levelling.h"

#define LOG_ROOT "/log"
#define OPEN_MAX_EVENTS 24
static const char *TAG = "event_log";
static wl_handle_t s_wl = WL_INVALID_HANDLE;
static SemaphoreHandle_t s_lock;
static char s_vehicle[24];
static uint16_t s_retention_days;

typedef struct {
    bool used;
    char code[5];
    time_t start;
    uint8_t start_speed;
    char note[40];
} open_event_t;
static open_event_t s_open[OPEN_MAX_EVENTS];

static void clean_field(char *dst, size_t n, const char *src)
{
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 1 < n; ++i) {
        char c = src[i];
        dst[j++] = (c == ',' || c == '\r' || c == '\n') ? '_' : c;
    }
    dst[j] = 0;
}

static void clean_filename_component(char *dst, size_t n, const char *src)
{
    size_t j = 0;
    for (size_t i = 0; src && src[i] && j + 1 < n; ++i) {
        unsigned char c = (unsigned char)src[i];
        dst[j++] = (isalnum(c) || c == '-' || c == '_') ? (char)c : '_';
    }
    if (!j && n > 1) {
        memcpy(dst, "UNSET", 6);
        return;
    }
    dst[j] = 0;
}

static const char *filename_date(const char *name)
{
    if (!name) return NULL;
    size_t len = strlen(name);
    if (len == 12 && !strcmp(name + 8, ".csv")) {
        for (size_t i = 0; i < 8; ++i)
            if (!isdigit((unsigned char)name[i])) return NULL;
        return name;
    }
    if (len < 14 || len > 36 || strcmp(name + len - 4, ".csv")) return NULL;
    size_t date_pos = len - 12;
    if (date_pos < 2 || name[date_pos - 1] != '_') return NULL;
    for (size_t i = 0; i + 1 < date_pos; ++i) {
        unsigned char c = (unsigned char)name[i];
        if (!(isalnum(c) || c == '-' || c == '_')) return NULL;
    }
    for (size_t i = date_pos; i < date_pos + 8; ++i)
        if (!isdigit((unsigned char)name[i])) return NULL;
    return name + date_pos;
}

static bool valid_filename(const char *name)
{
    return filename_date(name) != NULL;
}

static void format_date_time(time_t when, char date[11], char clock[9])
{
    struct tm t;
    localtime_r(&when, &t);
    strftime(date, 11, "%Y-%m-%d", &t);
    strftime(clock, 9, "%H:%M:%S", &t);
}

static void append_record(const char *code, const char *phase, time_t start, time_t end,
                          uint8_t start_speed, uint8_t end_speed, const char *note)
{
    struct tm local;
    localtime_r(&start, &local);
    char vehicle_file[24], path[96];
    clean_filename_component(vehicle_file, sizeof(vehicle_file), s_vehicle);
    snprintf(path, sizeof(path), LOG_ROOT "/%s_%04d%02d%02d.csv", vehicle_file,
             local.tm_year + 1900, local.tm_mon + 1, local.tm_mday);
    struct stat st;
    bool new_file = stat(path, &st) != 0;
    FILE *fp = fopen(path, "a");
    if (!fp) { ESP_LOGE(TAG, "Cannot append %s", path); return; }
    if (new_file)
        fputs("vehicle,event,phase,start_date,start_time,end_date,end_time,duration_s,start_speed_kph,end_speed_kph,note\n", fp);
    char sd[11], stime[9], ed[11] = "", etime[9] = "", safe_note[40];
    format_date_time(start, sd, stime);
    if (end) format_date_time(end, ed, etime);
    clean_field(safe_note, sizeof(safe_note), note);
    long duration = end >= start ? (long)(end - start) : 0;
    fprintf(fp, "%s,%s,%s,%s,%s,%s,%s,%ld,%u,%u,%s\n",
            s_vehicle, code, phase, sd, stime, ed, etime, duration,
            start_speed, end_speed, safe_note);
    fflush(fp);
    fsync(fileno(fp));
    fclose(fp);
}

static void purge_old(void)
{
    DIR *dir = opendir(LOG_ROOT);
    if (!dir) return;
    time_t now = time(NULL);
    struct dirent *entry;
    while ((entry = readdir(dir))) {
        const char *date = filename_date(entry->d_name);
        if (!date) continue;
        struct tm t = {.tm_isdst = -1};
        if (sscanf(date, "%4d%2d%2d", &t.tm_year, &t.tm_mon, &t.tm_mday) != 3) continue;
        t.tm_year -= 1900; t.tm_mon -= 1; t.tm_hour = 12;
        time_t file_day = mktime(&t);
        if (file_day > 0 && difftime(now, file_day) > (double)s_retention_days * 86400.0) {
            char path[48]; snprintf(path, sizeof(path), LOG_ROOT "/%.36s", entry->d_name);
            unlink(path);
        }
    }
    closedir(dir);
}

esp_err_t event_log_init(const char *vehicle, uint16_t retention_days)
{
    clean_field(s_vehicle, sizeof(s_vehicle), vehicle ? vehicle : "UNSET");
    s_retention_days = retention_days < 14 ? 14 : retention_days;
    esp_vfs_fat_mount_config_t cfg = {
        .format_if_mount_failed = true,
        .max_files = 4,
        .allocation_unit_size = 4096,
    };
    ESP_RETURN_ON_ERROR(esp_vfs_fat_spiflash_mount_rw_wl(LOG_ROOT, "logfs", &cfg, &s_wl), TAG, "mount");
    s_lock = xSemaphoreCreateMutex();
    if (!s_lock) return ESP_ERR_NO_MEM;
    purge_old();
    return ESP_OK;
}

esp_err_t event_log_set_vehicle(const char *vehicle)
{
    if (!vehicle || !vehicle[0] || strlen(vehicle) >= sizeof(s_vehicle) || !s_lock)
        return ESP_ERR_INVALID_ARG;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    clean_field(s_vehicle, sizeof(s_vehicle), vehicle);
    xSemaphoreGive(s_lock);
    return ESP_OK;
}

void event_log_transition(const rule_event_t *e)
{
    if (!e || !s_lock) return;
    time_t now = time(NULL);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    if (e->pulse) {
        append_record(e->code, "COMPLETE", now, now, e->speed_kph, e->speed_kph, e->note);
    } else if (e->active) {
        for (size_t i = 0; i < OPEN_MAX_EVENTS; ++i) if (!s_open[i].used) {
            s_open[i].used = true; snprintf(s_open[i].code, sizeof(s_open[i].code), "%s", e->code);
            s_open[i].start = now; s_open[i].start_speed = e->speed_kph;
            snprintf(s_open[i].note, sizeof(s_open[i].note), "%s", e->note);
            append_record(e->code, "START", now, 0, e->speed_kph, 0, e->note);
            break;
        }
    } else {
        for (size_t i = 0; i < OPEN_MAX_EVENTS; ++i) if (s_open[i].used && !strcmp(s_open[i].code, e->code)) {
            append_record(e->code, "COMPLETE", s_open[i].start, now,
                          s_open[i].start_speed, e->speed_kph,
                          s_open[i].note[0] ? s_open[i].note : e->note);
            s_open[i].used = false;
            break;
        }
    }
    xSemaphoreGive(s_lock);
}

int event_log_list(char *out, size_t n)
{
    if (!out || !n) return -1;
    xSemaphoreTake(s_lock, portMAX_DELAY);
    DIR *dir = opendir(LOG_ROOT);
    size_t used = 0;
    if (dir) {
        struct dirent *e;
        while ((e = readdir(dir)) && used + 38 < n)
            if (valid_filename(e->d_name)) used += snprintf(out + used, n - used, "%s\n", e->d_name);
        closedir(dir);
    }
    xSemaphoreGive(s_lock);
    return (int)used;
}

int event_log_read(const char *name, size_t offset, uint8_t *out, size_t max_len)
{
    if (!valid_filename(name) || !out) return -1;
    char path[48]; snprintf(path, sizeof(path), LOG_ROOT "/%.36s", name);
    xSemaphoreTake(s_lock, portMAX_DELAY);
    FILE *fp = fopen(path, "rb");
    int result = -1;
    if (fp && fseek(fp, (long)offset, SEEK_SET) == 0) result = (int)fread(out, 1, max_len, fp);
    if (fp) fclose(fp);
    xSemaphoreGive(s_lock);
    return result;
}
