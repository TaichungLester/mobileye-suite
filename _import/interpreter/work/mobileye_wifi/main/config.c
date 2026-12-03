#include "config.h"
#include "wifi_defaults.h"
#include <math.h>
#include <string.h>
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
static app_config_t current;
static SemaphoreHandle_t lock;
_Static_assert(offsetof(app_config_t,vehicle_no)==524,"Legacy config prefix must remain compatible");
_Static_assert(offsetof(app_config_t,secondary_upload_interval_sec)==560,"Vehicle config prefix must remain compatible");
static bool vehicle_valid(const char *s) {
 size_t n=strnlen(s,VEHICLE_NO_LEN);if(n>=VEHICLE_NO_LEN) return false;
 for(size_t i=0;i<n;i++) if((unsigned char)s[i]<32 || (unsigned char)s[i]==127) return false;
 return true;
}
static bool valid(const app_config_t *c) {
 return c->schema==CONFIG_SCHEMA && vehicle_valid(c->vehicle_no) && c->upload_interval_sec>=5 && c->upload_interval_sec<=3600 &&
 c->secondary_upload_interval_sec>=5 && c->secondary_upload_interval_sec<=3600 &&
 c->state_interval_sec>=5 && c->state_interval_sec<=3600 && c->heartbeat_interval_sec>=30 && c->heartbeat_interval_sec<=3600 &&
 c->poll_interval_sec>=30 && c->poll_interval_sec<=3600 && c->merge_ms>=100 && c->merge_ms<=10000 &&
 c->pdz_merge_ms>=100 && c->pdz_merge_ms<=3000 && c->threshold_ds>=1 && c->threshold_ds<=99 &&
 !(c->enabled_mask & ~((1u<<EV_COUNT)-1)) && strnlen(c->ssid,sizeof(c->ssid))<sizeof(c->ssid) &&
 strnlen(c->password,sizeof(c->password))<sizeof(c->password) &&
 strnlen(c->endpoint[0],URL_LEN)<URL_LEN && strnlen(c->endpoint[1],URL_LEN)<URL_LEN &&
 !strncmp(c->endpoint[0],"https://",8) && !strncmp(c->endpoint[1],"https://",8) &&
 (strlen(c->password)==0 || (strlen(c->password)>=8 && strlen(c->password)<=63));
}
esp_err_t config_init(void) {
 lock=xSemaphoreCreateMutex(); if(!lock) return ESP_ERR_NO_MEM;
 current=(app_config_t){.schema=CONFIG_SCHEMA,.version=1,.upload_interval_sec=20,.state_interval_sec=20,
 .heartbeat_interval_sec=300,.poll_interval_sec=300,.merge_ms=3000,.pdz_merge_ms=500,.secondary_upload_interval_sec=20,
 .threshold_ds=14,.enabled_mask=(1u<<EV_COUNT)-1,.upload_enabled=true};
 strcpy(current.endpoint[0],"https://www.csbus.com.tw/Api_Adas_ScheTime.aspx");
 strcpy(current.endpoint[1],"https://www.matificial.com/Api_Adas_ScheTime.aspx");
 nvs_handle_t n; esp_err_t err=nvs_open("adas_cfg",NVS_READWRITE,&n); if(err!=ESP_OK) return err;
 app_config_t saved={0}; size_t len=sizeof(saved); err=nvs_get_blob(n,"config",&saved,&len);
 if(err==ESP_OK && (len==524||len==560)) saved.secondary_upload_interval_sec=saved.upload_interval_sec;
 if(err==ESP_OK && (len==sizeof(saved)||len==524||len==560) && valid(&saved)) current=saved;
 nvs_close(n);
 // Saved credentials always win; defaults apply only when no SSID is configured.
 if(!current.ssid[0]) {
  strcpy(current.ssid,ADAS_FACTORY_WIFI_SSID);
  strcpy(current.password,ADAS_FACTORY_WIFI_PASSWORD);
 }
 return ESP_OK;
}
app_config_t config_get(void) { xSemaphoreTake(lock,portMAX_DELAY); app_config_t c=current; xSemaphoreGive(lock); return c; }
static bool integer(const cJSON *o,const char *key,uint32_t *dst) {
 const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,key); if(!v) return true;
 if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||v->valuedouble<0||v->valuedouble>UINT32_MAX||floor(v->valuedouble)!=v->valuedouble) return false;
 *dst=(uint32_t)v->valuedouble; return true;
}
static bool string(const cJSON *o,const char *key,char *dst,size_t size) {
 const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,key); if(!v) return true;
 if(!cJSON_IsString(v)||strlen(v->valuestring)>=size) return false;
 strcpy(dst,v->valuestring); return true;
}
esp_err_t config_apply_json(const cJSON *o,bool remote) {
 if(!cJSON_IsObject(o)) return ESP_ERR_INVALID_ARG;
 xSemaphoreTake(lock,portMAX_DELAY); app_config_t c=current;
 uint32_t incoming=0;
 if(!integer(o,"version",&incoming) || (remote && !incoming)) goto invalid;
 if(remote && incoming<=current.version) { xSemaphoreGive(lock); return ESP_OK; }
 if(!string(o,"vehicle_no",c.vehicle_no,sizeof(c.vehicle_no))) goto invalid;
 if(cJSON_HasObjectItem(o,"upload_interval_sec")) {
  if(cJSON_HasObjectItem(o,"primary_upload_interval_sec")||cJSON_HasObjectItem(o,"secondary_upload_interval_sec")) goto invalid;
  if(!integer(o,"upload_interval_sec",&c.upload_interval_sec)) goto invalid;
  c.secondary_upload_interval_sec=c.upload_interval_sec;
 }
 if(!integer(o,"primary_upload_interval_sec",&c.upload_interval_sec)||!integer(o,"secondary_upload_interval_sec",&c.secondary_upload_interval_sec)||!integer(o,"state_interval_sec",&c.state_interval_sec)||
 !integer(o,"heartbeat_interval_sec",&c.heartbeat_interval_sec)||!integer(o,"config_poll_interval_sec",&c.poll_interval_sec)||
 !integer(o,"merge_ms",&c.merge_ms)||!integer(o,"pdz_merge_ms",&c.pdz_merge_ms)||!integer(o,"enabled_mask",&c.enabled_mask)) goto invalid;
 const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,"headway_threshold_sec");
 if(v) { if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||v->valuedouble<0.1||v->valuedouble>9.9||fabs(v->valuedouble*10-round(v->valuedouble*10))>0.0001) goto invalid; c.threshold_ds=(uint16_t)lround(v->valuedouble*10); }
 // Only local setup may change credentials, destinations or upload master switch.
 if(!remote) {
  if(!string(o,"ssid",c.ssid,sizeof(c.ssid))||!string(o,"password",c.password,sizeof(c.password))||
  !string(o,"primary_url",c.endpoint[0],URL_LEN)||!string(o,"secondary_url",c.endpoint[1],URL_LEN)) goto invalid;
  v=cJSON_GetObjectItemCaseSensitive(o,"upload_enabled"); if(v) {if(!cJSON_IsBool(v)) goto invalid; c.upload_enabled=cJSON_IsTrue(v);}
 }
 c.version=remote?incoming:current.version+1;
 if(!valid(&c)) goto invalid;
 nvs_handle_t n; esp_err_t err=nvs_open("adas_cfg",NVS_READWRITE,&n);
 if(err==ESP_OK) { err=nvs_set_blob(n,"config",&c,sizeof(c)); if(err==ESP_OK) err=nvs_commit(n); nvs_close(n); }
 if(err==ESP_OK) current=c;
 xSemaphoreGive(lock); return err;
invalid: xSemaphoreGive(lock); return ESP_ERR_INVALID_ARG;
}
// Flat vendor replies have no version. Merge valid values under the config lock;
// persist only actual changes so repeated replies do not wear NVS or reset timers.
static bool reply_seconds(const cJSON *o,const char *key,uint32_t min,uint32_t *out) {
 const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,key);
 if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||v->valuedouble<min||v->valuedouble>3600||floor(v->valuedouble)!=v->valuedouble) return false;
 *out=(uint32_t)v->valuedouble;return true;
}
bool config_reply_is_douli(const char *url) {
 return url && (!strncmp(url,"https://www.matificial.com/",27)||!strncmp(url,"https://matificial.com/",23));
}
esp_err_t config_apply_reply(const cJSON *o,unsigned site,const char *reply_url) {
 if(!cJSON_IsObject(o)||site>1) return ESP_ERR_INVALID_ARG;
 xSemaphoreTake(lock,portMAX_DELAY);app_config_t c=current;bool changed=false;uint32_t seconds;
 // Ignore a response belonging to an endpoint that was changed while HTTP ran.
 if(!reply_url||strcmp(reply_url,c.endpoint[site])) {xSemaphoreGive(lock);return ESP_OK;}
 if(reply_seconds(o,"sample_rate",5,&seconds)) {
  uint32_t *period=site==0?&c.upload_interval_sec:&c.secondary_upload_interval_sec;
  if(*period!=seconds) {*period=seconds;changed=true;}
 }
 if(config_reply_is_douli(reply_url)) {
  if(reply_seconds(o,"diagno_rate",30,&seconds)&&seconds!=c.heartbeat_interval_sec) {c.heartbeat_interval_sec=seconds;changed=true;}
  const cJSON *v=cJSON_GetObjectItemCaseSensitive(o,"car_no");
  if(cJSON_IsString(v)) {
   const char *start=v->valuestring;while(*start==' ') start++;
   size_t n=strlen(start);while(n&&start[n-1]==' ') n--;
   if(n>0&&n<VEHICLE_NO_LEN) {
    char car[VEHICLE_NO_LEN]={0};memcpy(car,start,n);
    if(vehicle_valid(car)&&strcmp(car,c.vehicle_no)) {strcpy(c.vehicle_no,car);changed=true;}
   }
  }
 }
 if(!changed) {xSemaphoreGive(lock);return ESP_OK;}
 if(c.version==UINT32_MAX) {xSemaphoreGive(lock);return ESP_ERR_INVALID_ARG;}
 c.version++;nvs_handle_t n;esp_err_t err=nvs_open("adas_cfg",NVS_READWRITE,&n);
 if(err==ESP_OK) {err=nvs_set_blob(n,"config",&c,sizeof(c));if(err==ESP_OK) err=nvs_commit(n);nvs_close(n);}
 if(err==ESP_OK) current=c;
 xSemaphoreGive(lock);return err;
}
engine_config_t config_engine(const app_config_t *c) {
 engine_config_t ec={.merge_ms=c->merge_ms,.pdz_merge_ms=c->pdz_merge_ms,.stale_ms=1500,.threshold_ds=c->threshold_ds,.config_version=c->version,.enabled_mask=c->enabled_mask};
 memcpy(ec.vehicle_no,c->vehicle_no,sizeof(ec.vehicle_no));return ec;
}
cJSON *config_public_json(void) {
 app_config_t c=config_get(); cJSON *j=cJSON_CreateObject();
 cJSON_AddNumberToObject(j,"version",c.version); cJSON_AddStringToObject(j,"ssid",c.ssid);
 cJSON_AddStringToObject(j,"vehicle_no",c.vehicle_no);
 cJSON_AddBoolToObject(j,"password_saved",strlen(c.password)>0); cJSON_AddBoolToObject(j,"upload_enabled",c.upload_enabled);
 cJSON_AddStringToObject(j,"primary_url",c.endpoint[0]); cJSON_AddStringToObject(j,"secondary_url",c.endpoint[1]);
 cJSON_AddNumberToObject(j,"upload_interval_sec",c.upload_interval_sec); cJSON_AddNumberToObject(j,"state_interval_sec",c.state_interval_sec);
 cJSON_AddNumberToObject(j,"primary_upload_interval_sec",c.upload_interval_sec);cJSON_AddNumberToObject(j,"secondary_upload_interval_sec",c.secondary_upload_interval_sec);
 cJSON_AddNumberToObject(j,"heartbeat_interval_sec",c.heartbeat_interval_sec); cJSON_AddNumberToObject(j,"config_poll_interval_sec",c.poll_interval_sec);
 cJSON_AddNumberToObject(j,"merge_ms",c.merge_ms); cJSON_AddNumberToObject(j,"pdz_merge_ms",c.pdz_merge_ms);
 cJSON_AddNumberToObject(j,"headway_threshold_sec",c.threshold_ds/10.0); cJSON_AddNumberToObject(j,"enabled_mask",c.enabled_mask);
 return j;
}
