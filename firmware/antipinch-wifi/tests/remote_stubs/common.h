#pragma once
#include <stdbool.h>
#define TEST_APP_VERSION "0.4.0"
#include "../ota_stubs/common.h"
#include "../stubs/esp_err.h"
#define ESP_LOGW(...) ((void)0)
#define ESP_ERR_NVS_NOT_FOUND 9
extern int crypto_valid,verify_calls,http_status,open_error,hash_error;
extern int64_t http_length;
extern int synced,connected,save_error,queue_calls;
typedef struct {int x;} mbedtls_pk_context;
typedef struct {int x;} mbedtls_sha256_context;
static inline int mbedtls_sha256(const unsigned char *p,size_t n,unsigned char *d,int mode) {(void)p;(void)n;(void)mode;memset(d,0,32);return 0;}
static inline int mbedtls_sha256_starts(mbedtls_sha256_context *c,int mode) {(void)c;(void)mode;return 0;}
static inline int mbedtls_sha256_update(mbedtls_sha256_context *c,const unsigned char *p,size_t n) {(void)c;(void)p;(void)n;return hash_error;}
static inline int mbedtls_sha256_finish(mbedtls_sha256_context *c,unsigned char *d) {(void)c;memset(d,0,32);return 0;}
static inline void mbedtls_sha256_init(mbedtls_sha256_context *c) {(void)c;}
static inline void mbedtls_sha256_free(mbedtls_sha256_context *c) {(void)c;}
static inline int mbedtls_base64_decode(unsigned char *dst,size_t cap,size_t *len,const unsigned char *p,size_t n) {(void)p;(void)n;assert(cap==384);memset(dst,0,384);*len=384;return 0;}
#define MBEDTLS_MD_SHA256 1
static inline void mbedtls_pk_init(mbedtls_pk_context *c) {(void)c;}
static inline void mbedtls_pk_free(mbedtls_pk_context *c) {(void)c;}
static inline int mbedtls_pk_parse_public_key(mbedtls_pk_context *c,const unsigned char *p,size_t n) {(void)c;(void)p;(void)n;return 0;}
static inline int mbedtls_pk_verify(mbedtls_pk_context *c,int type,const unsigned char *d,size_t n,const unsigned char *s,size_t size) {(void)c;(void)type;(void)d;(void)n;(void)s;(void)size;verify_calls++;return crypto_valid?0:-1;}
typedef void *esp_http_client_handle_t;
typedef struct {const char *url;int timeout_ms;void *crt_bundle_attach;bool disable_auto_redirect;int buffer_size;} esp_http_client_config_t;
#define esp_crt_bundle_attach ((void*)1)
static inline void *esp_http_client_init(const esp_http_client_config_t *c) {assert(c->disable_auto_redirect&&c->crt_bundle_attach);return (void*)1;}
static inline int esp_http_client_open(void *c,int n) {(void)c;(void)n;return open_error;}
static inline int64_t esp_http_client_fetch_headers(void *c) {(void)c;return http_length;}
static inline int esp_http_client_get_status_code(void *c) {(void)c;return http_status;}
static inline bool esp_http_client_is_chunked_response(void *c) {(void)c;return false;}
static inline int esp_http_client_read(void *c,char *dst,int n) {(void)c;httpd_req_t r={.content_len=10000};return httpd_req_recv(&r,dst,n);}
static inline int esp_http_client_close(void *c) {(void)c;return 0;}
static inline int esp_http_client_cleanup(void *c) {(void)c;return 0;}
typedef int QueueHandle_t;
extern uint8_t queued[2048];extern size_t queue_size;extern int queue_available;
static inline int xQueueCreate(int n,size_t size) {assert(n==1&&size<=2048);queue_size=size;return 1;}
static inline int xQueueSend(int q,const void *p,unsigned ticks) {(void)q;(void)ticks;if(queue_available)return 0;memcpy(queued,p,queue_size);queue_available=1;queue_calls++;return 1;}
static inline int xQueueReceive(int q,void *p,unsigned ticks) {(void)q;(void)ticks;if(!queue_available)return 0;memcpy(p,queued,queue_size);queue_available=0;return 1;}
#define pdTRUE 1
#define pdPASS 1
static inline int xTaskCreate(void (*f)(void*),const char *name,int stack,void *arg,int priority,void *handle) {(void)f;(void)name;(void)stack;(void)arg;(void)priority;(void)handle;return 1;}
static inline void vTaskDelay(unsigned ticks) {fake_time+=(int64_t)ticks*1000;}
