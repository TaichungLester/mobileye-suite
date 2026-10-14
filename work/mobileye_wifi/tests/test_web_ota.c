#include "ota_stubs/common.h"
#include <stdio.h>
uint8_t input[12000],written[12000];
size_t offset,written_bytes,read_chunk,disconnect_at;
int begin_calls,abort_calls,end_calls,selected,restarts,confirmed,rolledback;
int fail_begin,fail_write,fail_end,fail_select,pending,timeout_reads,can_error;
int64_t fake_time,time_step;
char response[256],response_status[32],content_type[48];
#include "../main/web_ota.c"
static httpd_req_t req;
static void put32(uint8_t *p,uint32_t n) {for(int i=0;i<4;i++)p[i]=(uint8_t)(n>>(i*8));}
static void reset(void) {
 memset(input,0,sizeof(input));memset(written,0,sizeof(written));offset=written_bytes=0;read_chunk=17;disconnect_at=0;
 begin_calls=abort_calls=end_calls=selected=restarts=confirmed=rolledback=0;
 fail_begin=fail_write=fail_end=fail_select=pending=timeout_reads=can_error=0;fake_time=time_step=0;
 memset(response,0,sizeof(response));memset(response_status,0,sizeof(response_status));strcpy(content_type,"application/octet-stream");
 atomic_store(&busy,false);atomic_store(&reboot_ready,false);state="idle";
 req.content_len=10000;input[0]=0xe9;input[1]=3;input[12]=9;input[23]=1;put32(input+28,256);put32(input+32,0xabcd5432);
 strcpy((char*)input+48,"0.3.1");strcpy((char*)input+80,"mobileye_wifi");
}
static void assert_rejected(void) {web_ota_upload(&req);assert(selected==0&&!web_ota_busy()&&!atomic_load(&reboot_ready));assert(strcmp(state,"failed")==0);}
int main(void) {
 reset();web_ota_upload(&req);assert(begin_calls==1&&end_calls==1&&selected==1&&abort_calls==0);
 assert(written_bytes==req.content_len&&!memcmp(input,written,written_bytes));assert(strstr(response,"rebooting"));
 web_ota_tick();assert(!restarts);fake_time=2000001;web_ota_tick();assert(restarts==1);
 puts("PASS real upload handler: fragmented header / exact streaming bytes / verified image then select / delayed reboot");
 reset();strcpy(content_type,"multipart/form-data");assert_rejected();assert(!begin_calls);
 reset();req.content_len=0x300001;assert_rejected();assert(!begin_calls);
 reset();input[12]=0;assert_rejected();assert(!begin_calls);
 reset();strcpy((char*)input+80,"hello_world");assert_rejected();assert(!begin_calls);
 reset();strcpy((char*)input+48,"0.2.4");assert_rejected();assert(!begin_calls);
 reset();pending=ESP_OTA_IMG_PENDING_VERIFY;assert_rejected();assert(!begin_calls);
 reset();disconnect_at=100;assert_rejected();assert(!begin_calls);
 reset();disconnect_at=400;assert_rejected();assert(abort_calls==1);
 reset();timeout_reads=1;assert_rejected();assert(!begin_calls);
 reset();time_step=60000001;assert_rejected();assert(!begin_calls);
 reset();fail_begin=-1;assert_rejected();assert(!abort_calls);
 reset();fail_write=-1;assert_rejected();assert(abort_calls==1);
 reset();fail_end=-1;assert_rejected();assert(end_calls==1);
 reset();fail_select=-1;assert_rejected();assert(end_calls==1);
 reset();atomic_store(&busy,true);web_ota_upload(&req);assert(!begin_calls&&web_ota_busy());assert(!strcmp(response_status,"409 Conflict"));
 puts("PASS bad image / old version / pending verify / disconnect / timeout / flash failure never select new boot image");
 reset();web_ota_health_confirm();assert(!confirmed);
 pending=ESP_OTA_IMG_PENDING_VERIFY;web_ota_health_confirm();assert(confirmed==1&&!rolledback);
 can_error=-1;web_ota_health_confirm();assert(rolledback==1);
 puts("PASS self-check confirms pending app only / CAN driver check failure requests rollback");
}
