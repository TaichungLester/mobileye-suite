#include "cloud.h"
#include "config.h"
#include "clock_service.h"
#include "network.h"
#include "record_store.h"
#include "status_led.h"
#include "event_metrics.h"
#include "compact_json.h"
#include "remote_ota.h"
#include "live_buffer.h"
#include "driving_settings.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "esp_heap_caps.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#define RESPONSE_MAX 4096
static SemaphoreHandle_t buffer_lock;
static live_buffer_t *pending;
static event_record_t latest_sample;
static uint32_t sample_generation;
typedef struct {char text[RESPONSE_MAX+1];size_t length;bool overflow;} response_t;
uint32_t cloud_enqueue_errors(void) {return 0;}
void cloud_update_sample(const event_record_t *r) {
 xSemaphoreTake(buffer_lock,portMAX_DELAY);latest_sample=*r;sample_generation=network_generation();xSemaphoreGive(buffer_lock);
}
store_stats_t cloud_live_stats(void) {
 store_stats_t s={0};if(!buffer_lock) return s;
 xSemaphoreTake(buffer_lock,portMAX_DELAY);
 s.pending[0]=pending[0].count;s.pending[1]=pending[1].count;s.used=s.pending[0]+s.pending[1];s.capacity=LIVE_CAPACITY*2;
 for(int i=0;i<3;i++) {s.dropped[i]=pending[0].dropped[i]+pending[1].dropped[i];}
 xSemaphoreGive(buffer_lock);return s;
}
bool cloud_enqueue(const event_record_t *r,void *ctx) {
 (void)ctx;app_config_t c=config_get();xSemaphoreTake(buffer_lock,portMAX_DELAY);
 bool online=network_connected()&&c.upload_enabled;uint32_t gen=network_generation();
 for(int site=0;site<2;site++) live_add(&pending[site],r,online,gen);
 xSemaphoreGive(buffer_lock);
 // Discarded records are consumed, not retained by the engine for retry.
 return true;
}
static esp_err_t http_event(esp_http_client_event_t *evt) {
 if(evt->event_id==HTTP_EVENT_ON_DATA) {
  response_t *r=evt->user_data;size_t n=evt->data_len;
  if(n>RESPONSE_MAX-r->length) {r->overflow=true;return ESP_OK;}
  memcpy(r->text+r->length,evt->data,n);r->length+=n;r->text[r->length]=0;
 }
 return ESP_OK;
}
static bool post(unsigned endpoint,const app_config_t *cfg,const event_record_t *items,size_t count,bool poll,const event_record_t *sample) {
 cJSON *root=compact_batch(network_mac(),cfg->version,sample,items,count,poll);if(!root) return false;
 cJSON *record; cJSON_ArrayForEach(record,cJSON_GetObjectItemCaseSensitive(root,"data")) {
  const cJSON *code=cJSON_GetObjectItemCaseSensitive(record,"code");
  if(cJSON_IsString(code)&&!strcmp(code->valuestring,"DEVICE_STATUS"))
   cJSON_AddItemToObject(record,"wifi",network_status_json());
 }
 if(config_reply_is_douli(cfg->endpoint[endpoint]))cJSON_AddItemToObject(root,"ota_status",remote_ota_info());
 char *json=cJSON_PrintUnformatted(root);cJSON_Delete(root);if(!json) return false;
 response_t *response=calloc(1,sizeof(*response));if(!response) {free(json);return false;}
 esp_http_client_config_t h={.url=cfg->endpoint[endpoint],.method=HTTP_METHOD_POST,.timeout_ms=8000,.crt_bundle_attach=esp_crt_bundle_attach,
 .event_handler=http_event,.user_data=response,.buffer_size=1024,.disable_auto_redirect=true,.keep_alive_enable=true};
 esp_http_client_handle_t client=esp_http_client_init(&h);if(!client) {free(response);free(json);return false;}
 esp_http_client_set_header(client,"Content-Type","application/json");esp_http_client_set_post_field(client,json,strlen(json));
 status_led_upload_start();
 esp_err_t err=esp_http_client_perform(client);int status=esp_http_client_get_status_code(client);
 bool success=err==ESP_OK&&status==200;
 status_led_upload_end(success);
 if(success) {
  if(!response->overflow&&response->length) {
   cJSON *j=cJSON_ParseWithLength(response->text,response->length+1);
   bool flat=cJSON_IsObject(j)&&(cJSON_HasObjectItem(j,"sample_rate")||cJSON_HasObjectItem(j,"car_no")||cJSON_HasObjectItem(j,"diagno_rate"));
   uint32_t before=config_get().version;
   esp_err_t applied=ESP_OK;
   if(flat) applied=config_apply_reply(j,endpoint,cfg->endpoint[endpoint]);
   else if(endpoint==0) {
    const cJSON *legacy=cJSON_GetObjectItemCaseSensitive(j,"config");
    if(legacy) {
     cJSON *filtered=cJSON_Duplicate(legacy,true);
     if(!config_reply_is_douli(cfg->endpoint[endpoint])) {
      cJSON_DeleteItemFromObjectCaseSensitive(filtered,"vehicle_no");
      cJSON_DeleteItemFromObjectCaseSensitive(filtered,"heartbeat_interval_sec");
     }
     if(filtered) applied=config_apply_json(filtered,true);
     cJSON_Delete(filtered);
    }
   }
   if(applied!=ESP_OK) ESP_LOGW("cloud","site=%u config save rejected; previous settings retained",endpoint);
   app_config_t current=config_get();
   const cJSON *driving_reply=cJSON_GetObjectItemCaseSensitive(j,"driving_behavior");
   if(driving_reply&&config_reply_is_douli(cfg->endpoint[endpoint])&&!strcmp(current.endpoint[endpoint],cfg->endpoint[endpoint])) {
    esp_err_t drive_err=driving_settings_apply(driving_reply,true);
    if(drive_err!=ESP_OK)ESP_LOGW("cloud","driving_behavior rejected; previous settings retained");
   }
   if(applied==ESP_OK&&current.version!=before) ESP_LOGI("cloud","Reply applied site=%u config=%lu primary=%lu secondary=%lu heartbeat=%lu vehicle=%s",endpoint,
    (unsigned long)current.version,(unsigned long)current.upload_interval_sec,(unsigned long)current.secondary_upload_interval_sec,(unsigned long)current.heartbeat_interval_sec,current.vehicle_no);
   remote_ota_reply(j,endpoint,cfg->endpoint[endpoint]);
   cJSON_Delete(j);
  }
 }
 ESP_LOGI("cloud","site=%u records=%u HTTP=%d result=%s transport=%s",endpoint,(unsigned)count,status,success?"accepted":"failed-dropped",esp_err_to_name(err));
 esp_http_client_cleanup(client);free(response);free(json);return success;
}
typedef struct {const app_config_t *cfg;uint32_t generation;uint64_t *poll_due;event_record_t sample;} live_send_context_t;
static bool send_allowed(void *ctx) {
 live_send_context_t *s=ctx;
 return network_connected()&&network_generation()==s->generation&&config_get().upload_enabled;
}
static bool send_once(unsigned site,const event_record_t *r,size_t n,void *ctx) {
 live_send_context_t *s=ctx;bool ok=post(site,s->cfg,r,n,false,&s->sample);
 *s->poll_due=clock_mono_ms()+s->cfg->poll_interval_sec*1000ULL;
 return ok;
}
static void cloud_task(void *arg) {
 (void)arg;app_config_t initial=config_get();uint64_t now0=clock_mono_ms();
 uint64_t window[2]={now0+initial.upload_interval_sec*1000ULL+200,now0+initial.secondary_upload_interval_sec*1000ULL+200};
 uint64_t poll_due[2]={now0+1000,now0+1000},maintenance_due=0;
 uint32_t version=initial.version;
 ESP_LOGI("cloud","Independent windows: primary=%lu s secondary=%lu s; PSRAM capacity=%u records/site; config=%lu",
 (unsigned long)initial.upload_interval_sec,(unsigned long)initial.secondary_upload_interval_sec,LIVE_CAPACITY,(unsigned long)initial.version);
 event_record_t *items=heap_caps_calloc(LIVE_CAPACITY,sizeof(*items),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!items) {ESP_LOGE("cloud","PSRAM upload snapshot allocation failed");vTaskDelete(NULL);return;}
 for(;;) {
  uint64_t now=clock_mono_ms();app_config_t cfg=config_get();
  if(version!=cfg.version) {
   version=cfg.version;window[0]=now+cfg.upload_interval_sec*1000ULL+200;window[1]=now+cfg.secondary_upload_interval_sec*1000ULL+200;
   ESP_LOGI("cloud","Config=%lu applied: primary=%lu s secondary=%lu s",(unsigned long)version,(unsigned long)cfg.upload_interval_sec,(unsigned long)cfg.secondary_upload_interval_sec);
  }
  if(now>=maintenance_due) {clock_checkpoint();maintenance_due=now+60000;}
  bool online=network_connected()&&cfg.upload_enabled;uint32_t generation=network_generation();
  xSemaphoreTake(buffer_lock,portMAX_DELAY);
  for(int site=0;site<2;site++) {live_sync(&pending[site],generation,online);}
  xSemaphoreGive(buffer_lock);
  if(!online) {window[0]=now+cfg.upload_interval_sec*1000ULL+200;window[1]=now+cfg.secondary_upload_interval_sec*1000ULL+200;poll_due[0]=poll_due[1]=now+1000;}
  else {
   for(unsigned site=0;site<2;site++) if(clock_mono_ms()>=window[site]) {
    xSemaphoreTake(buffer_lock,portMAX_DELAY);
    size_t count=live_take(&pending[site],items);event_record_t sample=latest_sample;
    uint64_t sample_now=clock_mono_ms();
    if(sample_generation!=generation||sample_now-latest_sample.start_ms>1500) {memset(&sample,0,sizeof(sample));sample.fault_bits=16;}
    sample.start_ms=sample_now;sample.start_epoch_ms=clock_epoch_ms();sample.time_valid=sample.start_epoch_ms>0;
    xSemaphoreGive(buffer_lock);
    window[site]=clock_mono_ms()+(site==0?cfg.upload_interval_sec:cfg.secondary_upload_interval_sec)*1000ULL;
    live_send_context_t sending={&cfg,generation,&poll_due[site],sample};
    if(count) live_dispatch_site(site,items,count,send_allowed,send_once,&sending);
    else if(send_allowed(&sending)) send_once(site,NULL,0,&sending);
   }
   for(unsigned site=0;site<2;site++) if(clock_mono_ms()>=poll_due[site] && network_connected()&&network_generation()==generation&&config_get().upload_enabled) {
    post(site,&cfg,NULL,0,true,NULL);poll_due[site]=clock_mono_ms()+cfg.poll_interval_sec*1000ULL;
   }
  }
  vTaskDelay(pdMS_TO_TICKS(500));
 }
}
esp_err_t cloud_init(void) {
 pending=heap_caps_calloc(2,sizeof(*pending),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!pending) return ESP_ERR_NO_MEM;
 buffer_lock=xSemaphoreCreateMutex();if(!buffer_lock) return ESP_ERR_NO_MEM;
 return xTaskCreate(cloud_task,"cloud",16384,NULL,3,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
