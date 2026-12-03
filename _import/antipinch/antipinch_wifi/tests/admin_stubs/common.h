#pragma once
#include <stdbool.h>
#include "../ota_stubs/common.h"
#include "../stubs/esp_err.h"
#define ESP_ERR_NVS_NOT_FOUND 9
#define MBEDTLS_MD_SHA256 1
extern char authorization[160],auth_challenge[100],response_type[64];
static inline int admin_header(httpd_req_t *req,const char *key,char *dst,size_t size) {
 (void)req;assert(!strcmp(key,"Authorization"));if(!authorization[0])return -1;
 if(strlen(authorization)>=size)return -1;strcpy(dst,authorization);return 0;
}
static inline int admin_set_header(httpd_req_t *req,const char *key,const char *value) {
 (void)req;if(!strcmp(key,"WWW-Authenticate"))strcpy(auth_challenge,value);return 0;
}
#define httpd_req_get_hdr_value_str admin_header
#define httpd_resp_set_hdr admin_set_header
static inline void esp_fill_random(void *dst,size_t size) {static unsigned char counter=1;memset(dst,counter++,size);}
static inline void mbedtls_platform_zeroize(void *dst,size_t size) {memset(dst,0,size);}
static inline int mbedtls_pkcs5_pbkdf2_hmac_ext(int type,const unsigned char *p,size_t n,const unsigned char *salt,size_t salt_size,unsigned iterations,uint32_t size,unsigned char *out) {
 (void)type;assert(iterations==10000&&salt_size==16&&size==32);
 memset(out,salt[0],size);for(size_t i=0;i<n;i++)out[i%32]^=p[i];return 0;
}
// Fixture decoder accepts strings already decoded after "Basic "; real Base64 is SDK code.
static inline int mbedtls_base64_decode(unsigned char *dst,size_t cap,size_t *len,const unsigned char *p,size_t n) {
 if(n>cap)return -1;memcpy(dst,p,n);*len=n;return 0;
}
