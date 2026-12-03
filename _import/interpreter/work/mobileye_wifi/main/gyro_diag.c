#include "gyro_diag.h"
#include "gyro_diag_core.h"
#include "network.h"
#include "config.h"
#include "clock_service.h"
#include "web_ota.h"
#include "driving_settings.h"
#include "esp_app_desc.h"
#include "esp_random.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include <stdio.h>
#include <stdlib.h>
#if __has_include("gyro_diag_private.h")
#include "gyro_diag_private.h"
#endif
#ifndef GYRO_DIAG_TOKEN
#define GYRO_DIAG_TOKEN ""
#endif
#define DIAG_URL "https://lestercubi.tailbd3f34.ts.net/diagnostics/gyro"
#define DIAG_MAC "28:84:85:56:8A:EC"
#define JSON_BYTES 65536
static SemaphoreHandle_t guard;
static gyro_diag_core_t state;
static gyro_diag_sample_t *ring,*batch;
static uint32_t count,dropped;
static unsigned write_at;
static bool enabled;
static char boot[17];
static uint32_t http_ok,http_failed;
static int last_status;
static cJSON *info(const gyro_diag_core_t *s,uint64_t now) {
 cJSON *j=cJSON_CreateObject();if(!j)return NULL;
 cJSON_AddBoolToObject(j,"enabled",enabled);
 cJSON_AddNumberToObject(j,"frames",s->frames);cJSON_AddNumberToObject(j,"valid_frames",s->valid);
 cJSON_AddNumberToObject(j,"unavailable_frames",s->unavailable);cJSON_AddNumberToObject(j,"invalid_raw_frames",s->invalid_raw);
 cJSON_AddNumberToObject(j,"short_frames",s->short_frames);
 uint64_t age=now>=s->last?now-s->last:0;
 if(s->have_frame)cJSON_AddNumberToObject(j,"last_rx_age_ms",age);else cJSON_AddNullToObject(j,"last_rx_age_ms");
 cJSON_AddBoolToObject(j,"fresh",s->have_frame&&age<=1500);
 if(s->gaps) {
  cJSON_AddNumberToObject(j,"interval_min_ms",s->min_gap);cJSON_AddNumberToObject(j,"interval_max_ms",s->max_gap);
  cJSON_AddNumberToObject(j,"interval_mean_ms",(double)s->gap_sum/s->gaps);
 }
 if(s->have_valid) {
  cJSON_AddNumberToObject(j,"last_x_dps",s->last_raw*-0.00875);
  cJSON_AddNumberToObject(j,"min_x_dps",s->max_raw*-0.00875);
  cJSON_AddNumberToObject(j,"max_x_dps",s->min_raw*-0.00875);
 }
 return j;
}
cJSON *gyro_diag_info(void) {
 gyro_diag_core_t s={0};uint32_t ok=0,failed=0,drop=0;int status=0;
 if(guard){xSemaphoreTake(guard,portMAX_DELAY);s=state;ok=http_ok;failed=http_failed;drop=dropped;status=last_status;xSemaphoreGive(guard);}
 cJSON *j=info(&s,clock_mono_ms());
 cJSON_AddNumberToObject(j,"http_ok",ok);cJSON_AddNumberToObject(j,"http_failed",failed);
 cJSON_AddNumberToObject(j,"last_http_status",status);cJSON_AddNumberToObject(j,"dropped_samples",drop);
 return j;
}
void gyro_diag_feed(uint16_t id,const uint8_t *d,uint8_t dlc,uint64_t now,int64_t epoch) {
 if(!enabled||!guard||(id!=0x703&&id!=0x760))return;
 gyro_diag_sample_t r;bool online=network_connected()&&config_get().upload_enabled;
 xSemaphoreTake(guard,portMAX_DELAY);
 if(gyro_diag_core_feed(&state,id,d,dlc,now,epoch,&r)&&online) {
  ring[write_at]=r;write_at=(write_at+1)%GYRO_DIAG_CAPACITY;
  if(count<GYRO_DIAG_CAPACITY)count++;else dropped++;
 }
 xSemaphoreGive(guard);
}
static void diag_task(void *arg) {
 (void)arg;char *json=heap_caps_malloc(JSON_BYTES,MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!json){ESP_LOGE("gyro_diag","JSON allocation failed; diagnostic uploads disabled");vTaskDelete(NULL);return;}
 for(;;) {
  vTaskDelay(pdMS_TO_TICKS(20000));
  gyro_diag_core_t s;uint32_t n,drop;uint64_t now=clock_mono_ms();
  xSemaphoreTake(guard,portMAX_DELAY);s=state;n=count;drop=dropped;
  unsigned first=(write_at+GYRO_DIAG_CAPACITY-count)%GYRO_DIAG_CAPACITY;
  for(unsigned i=0;i<n;i++)batch[i]=ring[(first+i)%GYRO_DIAG_CAPACITY];
  count=0;xSemaphoreGive(guard);
  // No diagnostic backfill or retry. Normal cloud tasks and formats are untouched.
  if(!network_connected()||!config_get().upload_enabled||web_ota_busy())continue;
  cJSON *j=cJSON_CreateObject();if(!j)continue;
  cJSON_AddStringToObject(j,"schema_version","gyro.diag.v1");cJSON_AddStringToObject(j,"mac",network_mac());
  cJSON_AddStringToObject(j,"test_vehicle","EAL-3587");cJSON_AddStringToObject(j,"boot_id",boot);
  cJSON_AddStringToObject(j,"firmware_version",esp_app_get_description()->version);
  cJSON_AddNumberToObject(j,"sample_uptime_ms",now);
  int64_t epoch=clock_epoch_ms();if(epoch>0)cJSON_AddNumberToObject(j,"sample_time_ms",epoch);else cJSON_AddNullToObject(j,"sample_time_ms");
  cJSON_AddItemToObject(j,"gyro",info(&s,now));cJSON_AddNumberToObject(j,"dropped_samples",drop);
  cJSON_AddItemToObject(j,"driving_behavior",driving_settings_json());
  cJSON_AddStringToObject(j,"sample_columns","uptime_ms,time_ms,dlc,raw_hex,car_age_ms,car_byte0,car_byte1,speed_raw");
  char *prefix=cJSON_PrintUnformatted(j);cJSON_Delete(j);if(!prefix)continue;
  size_t used=strlen(prefix);bool fits=used+32<JSON_BYTES;
  if(fits){memcpy(json,prefix,used-1);used--;used+=(size_t)snprintf(json+used,JSON_BYTES-used,",\"samples\":[");}
  free(prefix);
  for(unsigned i=0;fits&&i<n;i++) {
   gyro_diag_sample_t *r=&batch[i];char hex[17];unsigned len=r->dlc<=8?r->dlc:8;
   for(unsigned k=0;k<len;k++)snprintf(hex+2*k,3,"%02X",r->raw[k]);
   hex[2*len]=0;
   char time[32];if(r->epoch>0)snprintf(time,sizeof(time),"%lld",(long long)r->epoch);else strcpy(time,"null");
   int w=snprintf(json+used,JSON_BYTES-used,"%s[%llu,%s,%u,\"%s\",%lu,%u,%u,%u]",i?",":"",(unsigned long long)r->mono,time,r->dlc,hex,(unsigned long)r->car_age,r->car0,r->car1,r->speed);
   if(w<0||(size_t)w+3>=JSON_BYTES-used)fits=false;else used+=(size_t)w;
  }
  if(!fits){ESP_LOGW("gyro_diag","oversize diagnostic batch discarded");continue;}
  memcpy(json+used,"]}",3);used+=2;
  esp_http_client_config_t cfg={.url=DIAG_URL,.method=HTTP_METHOD_POST,.timeout_ms=5000,.crt_bundle_attach=esp_crt_bundle_attach,.disable_auto_redirect=true,.buffer_size=512};
  esp_http_client_handle_t h=esp_http_client_init(&cfg);if(!h)continue;
  char auth[80];snprintf(auth,sizeof(auth),"Bearer %s",GYRO_DIAG_TOKEN);
  esp_http_client_set_header(h,"Authorization",auth);esp_http_client_set_header(h,"Content-Type","application/json");
  esp_http_client_set_post_field(h,json,(int)used);
  esp_err_t err=esp_http_client_perform(h);int status=esp_http_client_get_status_code(h);
  xSemaphoreTake(guard,portMAX_DELAY);last_status=status;if(err==ESP_OK&&status==200)http_ok++;else http_failed++;xSemaphoreGive(guard);
  ESP_LOGI("gyro_diag","Cubi HTTP=%d frames=%llu valid=%llu samples=%lu",status,(unsigned long long)s.frames,(unsigned long long)s.valid,(unsigned long)n);
  esp_http_client_cleanup(h);
 }
}
esp_err_t gyro_diag_init(void) {
 enabled=!strcmp(network_mac(),DIAG_MAC)&&strlen(GYRO_DIAG_TOKEN)==64;
 if(!enabled)return ESP_OK;
 guard=xSemaphoreCreateMutex();if(!guard){enabled=false;return ESP_ERR_NO_MEM;}
 ring=heap_caps_calloc(GYRO_DIAG_CAPACITY,sizeof(*ring),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 batch=heap_caps_calloc(GYRO_DIAG_CAPACITY,sizeof(*batch),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!ring||!batch){enabled=false;free(ring);free(batch);ring=NULL;batch=NULL;return ESP_ERR_NO_MEM;}
 snprintf(boot,sizeof(boot),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
 ESP_LOGI("gyro_diag","EAL-3587 diagnostics enabled; standard warnings unchanged");
 if(xTaskCreate(diag_task,"gyro_diag",6144,NULL,1,NULL)!=pdPASS){enabled=false;free(ring);free(batch);ring=NULL;batch=NULL;return ESP_ERR_NO_MEM;}
 return ESP_OK;
}
