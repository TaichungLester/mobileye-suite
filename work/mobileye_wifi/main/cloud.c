#include "cloud.h"
#include "config.h"
#include "clock_service.h"
#include "network.h"
#include "record_store.h"
#include "status_led.h"
#include "event_metrics.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <stdatomic.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "esp_app_desc.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#define RESPONSE_MAX 4096
static QueueHandle_t input;
static atomic_uint enqueue_errors;
typedef struct {char text[RESPONSE_MAX+1];size_t length;bool overflow;} response_t;
uint32_t cloud_enqueue_errors(void) {return atomic_load(&enqueue_errors);}
bool cloud_enqueue(const event_record_t *r,void *ctx) {(void)ctx;if(xQueueSend(input,r,0)==pdTRUE) return true;atomic_fetch_add(&enqueue_errors,1);return false;}
static void disk_task(void *arg) {
 (void)arg;event_record_t r;
 for(;;) if(xQueueReceive(input,&r,pdMS_TO_TICKS(1000))==pdTRUE) {
  while(store_put(&r)!=ESP_OK) {ESP_LOGE("store","Record write failed; preserving queued record and retrying");vTaskDelay(pdMS_TO_TICKS(1000));}
 }
}
static void timestamp(cJSON *j,const char *key,int64_t value,bool valid) {
 if(valid&&value>0) cJSON_AddNumberToObject(j,key,(double)value);else cJSON_AddNullToObject(j,key);
}
static cJSON *record_json(const event_record_t *r) {
 cJSON *j=cJSON_CreateObject();char id[64];
 snprintf(id,sizeof(id),"%s-%016llX-%lu",network_mac(),(unsigned long long)r->boot_id,(unsigned long)r->id);
 cJSON_AddStringToObject(j,"event_id",id);cJSON_AddNumberToObject(j,"version",r->version);cJSON_AddStringToObject(j,"code",event_code_name(r->code));
 cJSON_AddNumberToObject(j,"config_version",r->config_version);cJSON_AddBoolToObject(j,"time_valid",r->time_valid);
 cJSON_AddStringToObject(j,"vehicle_no",r->vehicle_no);
 cJSON_AddStringToObject(j,"time_source",r->time_valid?"device":"server_received_time");
 timestamp(j,"start_time_ms",r->start_epoch_ms,r->time_valid);timestamp(j,"last_seen_time_ms",r->last_epoch_ms,r->time_valid);
 if(r->code<EV_COUNT) {
  char source[12];snprintf(source,sizeof(source),"0x%03X",r->source);cJSON_AddStringToObject(j,"source_can_id",source);
  cJSON_AddBoolToObject(j,"ongoing",!r->closed);cJSON_AddStringToObject(j,"end_reason",event_end_name(r->reason));
  timestamp(j,"end_time_ms",r->last_epoch_ms,r->time_valid&&r->closed);
  event_add_metrics(j,r);
  if(r->code==EV_HEADWAY_LOW) cJSON_AddNumberToObject(j,"headway_threshold_sec",r->threshold_ds/10.0);
  if(r->min_headway_ds) cJSON_AddNumberToObject(j,"min_headway_sec",r->min_headway_ds/10.0);
 }
 cJSON_AddNumberToObject(j,"start_uptime_ms",(double)r->start_ms);cJSON_AddNumberToObject(j,"last_seen_uptime_ms",(double)r->last_ms);
 if(r->speed_valid) cJSON_AddNumberToObject(j,"speed_kph",r->speed_kph);else cJSON_AddNullToObject(j,"speed_kph");
 cJSON_AddBoolToObject(j,"headway_valid",r->headway_valid);
 if(r->headway_valid) cJSON_AddNumberToObject(j,"headway_sec",r->headway_ds/10.0);else cJSON_AddNullToObject(j,"headway_sec");
 // Approximation only: ME6 standard frame provides time headway, not object range.
 if(r->headway_valid&&r->speed_valid) cJSON_AddNumberToObject(j,"estimated_distance_m",r->speed_kph/3.6*(r->headway_ds/10.0));
 else cJSON_AddNullToObject(j,"estimated_distance_m");
 cJSON_AddNumberToObject(j,"can_valid_mask",r->can_valid_mask);cJSON_AddNumberToObject(j,"fault_bits",r->fault_bits);
 if(r->code==EV_HEARTBEAT) {
  cJSON_AddStringToObject(j,"firmware_version",esp_app_get_description()->version);
  cJSON_AddNumberToObject(j,"dropped_heartbeat",r->dropped_heartbeat);cJSON_AddNumberToObject(j,"dropped_state",r->dropped_state);
  cJSON_AddNumberToObject(j,"dropped_event",r->dropped_event);cJSON_AddNumberToObject(j,"persistence_errors",r->persistence_errors);
  cJSON_AddNumberToObject(j,"upload_interval_sec",r->upload_interval_sec);cJSON_AddNumberToObject(j,"heartbeat_interval_sec",r->heartbeat_interval_sec);
 }
 return j;
}
static esp_err_t http_event(esp_http_client_event_t *evt) {
 if(evt->event_id==HTTP_EVENT_ON_DATA) {
  response_t *r=evt->user_data;size_t n=evt->data_len;
  if(n>RESPONSE_MAX-r->length) {r->overflow=true;return ESP_OK;}
  memcpy(r->text+r->length,evt->data,n);r->length+=n;r->text[r->length]=0;
 }
 return ESP_OK;
}
static bool post(unsigned endpoint,const app_config_t *cfg,const store_item_t *items,size_t count,bool poll) {
 cJSON *root=cJSON_CreateObject();if(!root) return false;
 cJSON_AddStringToObject(root,"schema_version","adas.v1");cJSON_AddStringToObject(root,"mac",network_mac());
 cJSON_AddStringToObject(root,"message_type",poll?"config_poll":"batch");cJSON_AddNumberToObject(root,"config_version",cfg->version);
 int64_t epoch=clock_epoch_ms();timestamp(root,"sent_time_ms",epoch,epoch>0);
 cJSON *records=cJSON_AddArrayToObject(root,"data");for(size_t i=0;i<count;i++) cJSON_AddItemToArray(records,record_json(&items[i].record));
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
  if(count && store_ack(endpoint,items,count)!=ESP_OK) ESP_LOGW("cloud","ACK could not persist, duplicate retry is possible");
  // Only the primary site may update settings; ignore secondary configuration.
  if(endpoint==0&&!response->overflow&&response->length) {
   cJSON *j=cJSON_ParseWithLength(response->text,response->length+1);const cJSON *config=cJSON_GetObjectItemCaseSensitive(j,"config");
   if(config && config_apply_json(config,true)!=ESP_OK) ESP_LOGW("cloud","Remote config rejected; previous valid config retained");
   cJSON_Delete(j);
  }
 }
 ESP_LOGI("cloud","site=%u records=%u HTTP=%d result=%s",endpoint,(unsigned)count,status,success?"accepted":esp_err_to_name(err));
 esp_http_client_cleanup(client);free(response);free(json);return success;
}
static void cloud_task(void *arg) {
 (void)arg;app_config_t initial=config_get();uint64_t now0=clock_mono_ms();
 uint64_t next[2]={0,0},window[2]={now0+initial.upload_interval_sec*1000ULL+200,now0+initial.upload_interval_sec*1000ULL+200};
 uint64_t limit[2]={0,0},poll_due=now0+initial.poll_interval_sec*1000ULL,maintenance_due=0;
 uint32_t backoff[2]={5,5},version=initial.version;bool draining[2]={false,false};
 store_item_t *items=calloc(STORE_BATCH_MAX,sizeof(*items));if(!items) {vTaskDelete(NULL);return;}
 for(;;) {
  uint64_t now=clock_mono_ms();app_config_t cfg=config_get();
  if(version!=cfg.version) {version=cfg.version;for(int i=0;i<2;i++) window[i]=now+cfg.upload_interval_sec*1000ULL+200;poll_due=now+cfg.poll_interval_sec*1000ULL;}
  if(now>=maintenance_due) {store_expire();clock_checkpoint();maintenance_due=now+60000;}
  if(network_connected()&&cfg.upload_enabled) {
   for(unsigned site=0;site<2;site++) {
    if(now<next[site]) continue;
    if(now>=window[site]) {limit[site]=store_highwater();draining[site]=true;window[site]=now+cfg.upload_interval_sec*1000ULL;}
    size_t count=draining[site]?store_batch(site,items,STORE_BATCH_MAX,limit[site]):0;
    if(!count) draining[site]=false;
    bool poll=site==0&&!count&&now>=poll_due;
    if(!count&&!poll) {next[site]=now+500;continue;}
    if(post(site,&cfg,items,count,poll)) {backoff[site]=5;next[site]=clock_mono_ms()+1000;if(site==0) poll_due=clock_mono_ms()+cfg.poll_interval_sec*1000ULL;}
    else {next[site]=clock_mono_ms()+backoff[site]*1000ULL;if(backoff[site]<300) {backoff[site]*=2;if(backoff[site]>300) backoff[site]=300;}}
   }
  }
  vTaskDelay(pdMS_TO_TICKS(500));
 }
}
esp_err_t cloud_init(void) {
 input=xQueueCreate(64,sizeof(event_record_t));if(!input) return ESP_ERR_NO_MEM;
 if(xTaskCreate(disk_task,"record_writer",4096,NULL,5,NULL)!=pdPASS) return ESP_ERR_NO_MEM;
 return xTaskCreate(cloud_task,"cloud",16384,NULL,3,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
