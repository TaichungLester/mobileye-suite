#include "admin_stubs/common.h"
#include "../stubs/nvs.h"
#include <stdio.h>
uint8_t input[12000],written[12000];size_t offset,written_bytes,read_chunk,disconnect_at;
int begin_calls,abort_calls,end_calls,selected,restarts,confirmed,rolledback,fail_begin,fail_write,fail_end,fail_select,pending,timeout_reads,can_error;
int64_t fake_time,time_step;
char response[256],response_status[32],content_type[48],authorization[160],auth_challenge[100],response_type[64];
static uint8_t stored[128],staged[128];static size_t stored_len,staged_len;static bool fail_save;
int nvs_open(const char *name,int mode,int *handle) {(void)mode;assert(!strcmp(name,"adas_admin"));*handle=1;return 0;}
int nvs_get_blob(int h,const char *key,void *dst,size_t *len) {(void)h;(void)key;if(!stored_len)return ESP_ERR_NVS_NOT_FOUND;assert(*len>=stored_len);memcpy(dst,stored,stored_len);*len=stored_len;return 0;}
int nvs_set_blob(int h,const char *key,const void *p,size_t size) {(void)h;(void)key;if(fail_save)return -1;assert(size<sizeof(staged));memcpy(staged,p,size);staged_len=size;return 0;}
int nvs_commit(int h) {(void)h;if(fail_save)return -1;memcpy(stored,staged,staged_len);stored_len=staged_len;return 0;}
void nvs_close(int h) {(void)h;}
#include "../main/admin_auth.c"
int main(void) {
 httpd_req_t req={0};assert(admin_auth_init("ADAS_568AEC")==0);assert(admin_auth_is_default());assert(stored_len>0);
 assert(!admin_auth_allowed(&req));assert(!strcmp(response_status,"401 Unauthorized"));assert(strstr(auth_challenge,"Basic realm=\"ADAS_568AEC\""));
 strcpy(authorization,"Basic admin:admin123456");assert(admin_auth_allowed(&req));
 strcpy(authorization,"Basic other:admin123456");assert(!admin_auth_allowed(&req));
 strcpy(authorization,"Basic admin:wrongwrong");for(int i=0;i<4;i++)assert(!admin_auth_allowed(&req));
 strcpy(authorization,"Basic admin:admin123456");assert(!admin_auth_allowed(&req));assert(!strcmp(response_status,"429 Too Many Requests"));
 fake_time=61000000;assert(admin_auth_allowed(&req));
 assert(admin_auth_change("wrongwrong","new-password-123")==ESP_ERR_INVALID_ARG);
 fail_save=true;assert(admin_auth_change("admin123456","new-password-123")!=0);assert(admin_auth_allowed(&req));fail_save=false;
 assert(admin_auth_change("admin123456","new-password-123")==0);assert(!admin_auth_is_default());assert(!admin_auth_allowed(&req));
 strcpy(authorization,"Basic admin:new-password-123");assert(admin_auth_allowed(&req));
 ready=false;memset(&saved,0,sizeof(saved));assert(admin_auth_init("ADAS_568AEC")==0);assert(admin_auth_allowed(&req));
 assert(admin_auth_change("new-password-123","short")==ESP_ERR_INVALID_ARG);
 puts("PASS default admin / protected API / bad user+password / throttling / NVS failure preserves password / change + reboot persist");
}
