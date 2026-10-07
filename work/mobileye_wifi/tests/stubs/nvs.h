#pragma once
#include <stddef.h>
#include "esp_err.h"
typedef int nvs_handle_t;
#define NVS_READWRITE 1
#define NVS_READONLY 0
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *n);
esp_err_t nvs_get_blob(nvs_handle_t n,const char *key,void *dst,size_t *len);
esp_err_t nvs_set_blob(nvs_handle_t n,const char *key,const void *src,size_t len);
esp_err_t nvs_commit(nvs_handle_t n);
void nvs_close(nvs_handle_t n);
