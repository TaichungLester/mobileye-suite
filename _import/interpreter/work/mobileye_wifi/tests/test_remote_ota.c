// Exercise production admission/state/download logic with mocked ESP/NVS/TLS/crypto calls.
// Actual RSA signing/tamper verification is independently tested by test_ota_sign.py.
#include "remote_stubs/common.h"
#include "../main/config.h"
#include "../main/remote_ota.h"
#include <stdio.h>
uint8_t input[12000],written[12000],queued[2048];
size_t offset,written_bytes,read_chunk,disconnect_at,queue_size;
int begin_calls,abort_calls,end_calls,selected,restarts,confirmed,rolledback;
int fail_begin,fail_write,fail_end,fail_select,pending,timeout_reads,can_error;
int64_t fake_time,time_step,http_length;
char response[256],response_status[32],content_type[48];
int crypto_valid,verify_calls,http_status,open_error,hash_error,synced,connected,save_error,queue_calls,queue_available;
static app_config_t cfg;static uint8_t storage[512],staged[512];static size_t storage_len,staged_len;
app_config_t config_get(void) {return cfg;}
bool config_reply_is_douli(const char *s) {return !strncmp(s,"https://www.matificial.com/",27);}
const char *network_mac(void) {return "28:84:85:56:8A:EC";}
bool network_connected(void) {return connected;}
uint32_t network_generation(void) {return 1;}
uint64_t clock_mono_ms(void) {fake_time+=time_step;return fake_time/1000;}
int64_t clock_epoch_ms(void) {return 1000000+clock_mono_ms();}
bool clock_network_synced(void) {return synced;}
bool web_ota_busy(void) {return false;}
bool web_ota_claim(void) {return true;}
void web_ota_release(void) {}
void web_ota_schedule_reboot(void) {restarts++;}
int nvs_open(const char *name,int mode,int *n) {(void)mode;assert(!strcmp(name,"adas_ota"));*n=1;return 0;}
int nvs_get_blob(int n,const char *key,void *dst,size_t *len) {(void)n;(void)key;if(!storage_len)return ESP_ERR_NVS_NOT_FOUND;assert(*len>=storage_len);memcpy(dst,storage,storage_len);*len=storage_len;return 0;}
int nvs_set_blob(int n,const char *key,const void *src,size_t len) {(void)n;(void)key;if(save_error)return -1;assert(len<=512);memcpy(staged,src,len);staged_len=len;return 0;}
int nvs_commit(int n) {(void)n;if(save_error)return -1;memcpy(storage,staged,staged_len);storage_len=staged_len;return 0;}
void nvs_close(int n) {(void)n;}
#define asm(x)
const char ota_public_key_start[]="mock public key";
#include "../main/remote_ota.c"
static void put32(uint8_t *p,uint32_t n) {for(int i=0;i<4;i++)p[i]=(uint8_t)(n>>(i*8));}
static void reset(void) {
 memset(input,0,sizeof(input));offset=written_bytes=0;read_chunk=17;disconnect_at=0;
 begin_calls=abort_calls=end_calls=selected=restarts=0;fail_begin=fail_write=fail_end=fail_select=pending=timeout_reads=can_error=0;
 fake_time=time_step=0;http_length=10000;crypto_valid=synced=connected=1;verify_calls=open_error=hash_error=save_error=queue_calls=queue_available=0;http_status=200;
 storage_len=staged_len=0;saved=(remote_saved_t){.schema=1};boot_check=false;atomic_store(&ready,false);
 strcpy(cfg.endpoint[0],"https://www.csbus.com.tw/Api_Adas_ScheTime.aspx");strcpy(cfg.endpoint[1],"https://www.matificial.com/Api_Adas_ScheTime.aspx");
 strcpy(((esp_app_desc_t*)esp_app_get_description())->version,"0.4.0");
 input[0]=0xe9;input[1]=3;input[12]=9;input[23]=1;put32(input+28,256);put32(input+32,0xabcd5432);strcpy((char*)input+48,"0.4.1");strcpy((char*)input+80,"mobileye_wifi");
 assert(remote_ota_init()==0);assert(!saved.enabled);assert(remote_ota_set_enabled(true)==0);
}
static cJSON *reply(void) {
 cJSON *root=cJSON_CreateObject(),*j=cJSON_AddObjectToObject(root,"ota");
 cJSON_AddStringToObject(j,"command_id","test1");cJSON_AddNumberToObject(j,"sequence",1);cJSON_AddStringToObject(j,"target_mac",network_mac());
 cJSON_AddStringToObject(j,"version","0.4.1");cJSON_AddStringToObject(j,"url","https://www.matificial.com/firmware/test.bin");cJSON_AddNumberToObject(j,"size",10000);
 char hash[65],sig[513];memset(hash,'0',64);hash[64]=0;memset(sig,'A',512);sig[512]=0;
 cJSON_AddStringToObject(j,"sha256",hash);cJSON_AddStringToObject(j,"signature",sig);cJSON_AddBoolToObject(j,"maintenance",true);cJSON_AddNumberToObject(j,"expires_time_ms",2000000);return root;
}
static remote_job_t admit(void) {cJSON *j=reply();remote_ota_reply(j,1,cfg.endpoint[1]);cJSON_Delete(j);assert(saved.sequence==1&&saved.state==R_QUEUED);remote_job_t job;assert(xQueueReceive(queue,&job,0));return job;}
int main(void) {
 reset();cJSON *j=reply();remote_ota_set_enabled(false);remote_ota_reply(j,1,cfg.endpoint[1]);assert(!queue_calls);
 remote_ota_set_enabled(true);synced=0;remote_ota_reply(j,1,cfg.endpoint[1]);assert(!queue_calls);synced=1;
 remote_ota_reply(j,0,cfg.endpoint[0]);assert(!queue_calls);remote_ota_reply(j,1,"https://www.matificial.com/old");assert(!queue_calls);
 crypto_valid=0;remote_ota_reply(j,1,cfg.endpoint[1]);assert(!queue_calls&&verify_calls==1);crypto_valid=1;
 save_error=1;remote_ota_reply(j,1,cfg.endpoint[1]);assert(!queue_calls&&saved.sequence==0);save_error=0;
 remote_ota_reply(j,1,cfg.endpoint[1]);assert(queue_calls==1&&saved.sequence==1);
 remote_ota_reply(j,1,cfg.endpoint[1]);assert(queue_calls==1);
 set_result(R_FAILED,"test");queue_available=0;remote_ota_reply(j,1,cfg.endpoint[1]);assert(queue_calls==1);
 atomic_store(&ready,false);assert(remote_ota_init()==0);remote_ota_reply(j,1,cfg.endpoint[1]);assert(queue_calls==1);cJSON_Delete(j);
 puts("PASS production admission: local opt-in / live SNTP / owner + current URL / signature / NVS failure / replay across reboot");
 reset();remote_job_t job=admit();set_result(R_DOWNLOADING,"");assert(!download(&job));assert(selected==1&&end_calls==1&&saved.state==R_PENDING_BOOT);
 assert(written_bytes==10000&&!memcmp(input,written,10000));assert(remote_ota_set_enabled(false)==ESP_ERR_INVALID_STATE);
 strcpy(((esp_app_desc_t*)esp_app_get_description())->version,"0.4.1");atomic_store(&ready,false);assert(remote_ota_init()==0&&boot_check);
 remote_ota_confirm_boot();assert(saved.state==R_SUCCESS);
 puts("PASS exact image streaming / persisted pending boot / new version confirmed after startup");
 reset();job=admit();set_result(R_PENDING_BOOT,"");atomic_store(&ready,false);assert(remote_ota_init()==0&&saved.state==R_ROLLED_BACK);
 reset();job=admit();atomic_store(&ready,false);assert(remote_ota_init()==0&&saved.state==R_FAILED);assert(!strcmp(saved.error,"interrupted_by_reboot"));
 puts("PASS rollback report / interrupted queued command not resumed after reboot");
 for(int scenario=0;scenario<10;scenario++) {
  reset();job=admit();set_result(R_DOWNLOADING,"");
  switch(scenario){case 0:http_status=302;break;case 1:http_length=9999;break;case 2:open_error=-1;break;case 3:disconnect_at=400;break;case 4:fail_write=-1;break;case 5:fail_end=-1;break;case 6:job.command.sha256[0]='1';break;case 7:connected=0;break;case 8:remote_ota_set_enabled(false);break;case 9:input[48]='9';break;}
  const char *error=download(&job);assert(error&&selected==0);set_result(R_FAILED,error);assert(saved.sequence==1);
 }
 puts("PASS redirect/status/size/TLS/disconnect/write/image/hash/cancel/version failures never select boot image");
}
