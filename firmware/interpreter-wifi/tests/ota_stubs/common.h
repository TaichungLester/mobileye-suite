#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <assert.h>
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERROR_CHECK(e) assert((e)==0)
#define HTTPD_SOCK_ERR_TIMEOUT -3
#define ESP_LOGI(...) ((void)0)
#define ESP_LOGE(...) ((void)0)
typedef struct {size_t content_len;void *handle;} httpd_req_t;
typedef struct {size_t size;} esp_partition_t;
typedef unsigned esp_ota_handle_t;
typedef int esp_ota_img_states_t;
#define ESP_OTA_IMG_PENDING_VERIFY 1
typedef struct {uint8_t data[24];} esp_image_header_t;
typedef struct {uint8_t data[8];} esp_image_segment_header_t;
typedef struct {uint8_t data[16];char version[32];uint8_t rest[208];} esp_app_desc_t;
typedef struct {int state;} twai_status_info_t;
extern uint8_t input[12000],written[12000];
extern size_t offset,written_bytes,read_chunk,disconnect_at;
extern int begin_calls,abort_calls,end_calls,selected,restarts,confirmed,rolledback;
extern int fail_begin,fail_write,fail_end,fail_select,pending,timeout_reads,can_error;
extern int64_t fake_time,time_step;
extern char response[256],response_status[32],content_type[48];
static esp_partition_t current={0x300000},inactive={0x300000};
static inline const esp_partition_t *esp_ota_get_next_update_partition(void *p) {(void)p;return &inactive;}
static inline const esp_partition_t *esp_ota_get_running_partition(void) {return &current;}
#ifndef TEST_APP_VERSION
#define TEST_APP_VERSION "0.3.0"
#endif
static inline const esp_app_desc_t *esp_app_get_description(void) {static esp_app_desc_t a={.version=TEST_APP_VERSION};return &a;}
static inline int esp_ota_get_state_partition(const esp_partition_t *p,int *s) {(void)p;*s=pending;return 0;}
static inline int httpd_req_get_hdr_value_str(httpd_req_t *r,const char *key,char *dst,size_t size) {(void)r;(void)key;if(strlen(content_type)>=size)return -1;strcpy(dst,content_type);return 0;}
static inline int httpd_req_recv(httpd_req_t *r,char *dst,size_t n) {
 if(timeout_reads)return HTTPD_SOCK_ERR_TIMEOUT;
 if(disconnect_at&&offset>=disconnect_at)return -1;
 if(n>read_chunk)n=read_chunk;if(n>r->content_len-offset)n=r->content_len-offset;
 memcpy(dst,input+offset,n);offset+=n;return (int)n;
}
static inline int httpd_resp_set_status(httpd_req_t *r,const char *s) {(void)r;strcpy(response_status,s);return 0;}
static inline int httpd_resp_set_type(httpd_req_t *r,const char *s) {(void)r;(void)s;return 0;}
static inline int httpd_resp_set_hdr(httpd_req_t *r,const char *k,const char *s) {(void)r;(void)k;(void)s;return 0;}
static inline int httpd_resp_sendstr(httpd_req_t *r,const char *s) {(void)r;strncpy(response,s,255);return 0;}
static inline int httpd_req_to_sockfd(httpd_req_t *r) {(void)r;return 1;}
static inline int httpd_sess_trigger_close(void *h,int fd) {(void)h;(void)fd;return 0;}
static inline int esp_ota_begin(const esp_partition_t *p,size_t n,unsigned *h) {(void)p;(void)n;begin_calls++;*h=1;return fail_begin;}
static inline int esp_ota_write(unsigned h,const void *data,size_t n) {(void)h;if(fail_write)return -1;memcpy(written+written_bytes,data,n);written_bytes+=n;return 0;}
static inline int esp_ota_abort(unsigned h) {(void)h;abort_calls++;return 0;}
static inline int esp_ota_end(unsigned h) {(void)h;end_calls++;return fail_end;}
static inline int esp_ota_set_boot_partition(const esp_partition_t *p) {(void)p;if(fail_select)return -1;selected++;return 0;}
static inline int64_t esp_timer_get_time(void) {fake_time+=time_step;return fake_time;}
static inline void esp_restart(void) {restarts++;}
static inline int twai_get_status_info(twai_status_info_t *s) {(void)s;return can_error;}
static inline int esp_ota_mark_app_valid_cancel_rollback(void) {confirmed++;return 0;}
static inline int esp_ota_mark_app_invalid_rollback_and_reboot(void) {rolledback++;return 0;}
