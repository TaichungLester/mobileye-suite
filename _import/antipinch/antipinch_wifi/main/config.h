#pragma once
#include "event_engine.h"
#include "esp_err.h"
#include "cJSON.h"
#define CONFIG_SCHEMA 1
#define URL_LEN 192
typedef struct {
 uint32_t schema, version, upload_interval_sec, state_interval_sec, heartbeat_interval_sec, poll_interval_sec;
 uint32_t merge_ms, pdz_merge_ms, enabled_mask;
 uint16_t threshold_ds;
 bool upload_enabled;
 char ssid[33], password[65], endpoint[2][URL_LEN];
 uint8_t legacy_padding[3];
 char vehicle_no[VEHICLE_NO_LEN];
 uint8_t vehicle_padding[3];
 uint32_t secondary_upload_interval_sec;
} app_config_t;
esp_err_t config_init(void);
app_config_t config_get(void);
esp_err_t config_apply_json(const cJSON *object, bool remote);
esp_err_t config_apply_reply(const cJSON *object,unsigned site,const char *reply_url);
bool config_reply_is_douli(const char *url);
engine_config_t config_engine(const app_config_t *config);
cJSON *config_public_json(void);
