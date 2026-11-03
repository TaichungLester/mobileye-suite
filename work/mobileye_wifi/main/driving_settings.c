#include "driving_settings.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include <math.h>
#include <string.h>
static SemaphoreHandle_t guard;
static driving_config_t current;
static bool valid(const driving_config_t *c) {
 return c->schema==1&&isfinite(c->accel_medium_mps2)&&isfinite(c->accel_heavy_mps2)&&
 isfinite(c->decel_medium_mps2)&&isfinite(c->decel_heavy_mps2)&&isfinite(c->turn_threshold_mps2)&&
 c->accel_medium_mps2>=.1f&&c->accel_heavy_mps2>c->accel_medium_mps2&&c->accel_heavy_mps2<=10&&
 c->decel_medium_mps2>=.1f&&c->decel_heavy_mps2>c->decel_medium_mps2&&c->decel_heavy_mps2<=10&&
 c->turn_threshold_mps2>=.2f&&c->turn_threshold_mps2<=8&&c->turn_min_speed_kph>=3&&c->turn_min_speed_kph<=100;
}
esp_err_t driving_settings_init(void) {
 current=driving_defaults();guard=xSemaphoreCreateMutex();if(!guard)return ESP_ERR_NO_MEM;
 nvs_handle_t n;esp_err_t err=nvs_open("adas_drive",NVS_READWRITE,&n);if(err!=ESP_OK)return err;
 driving_config_t saved={0};size_t size=sizeof(saved);err=nvs_get_blob(n,"config",&saved,&size);nvs_close(n);
 if(err==ESP_OK&&size==sizeof(saved)&&valid(&saved))current=saved;
 return ESP_OK;
}
driving_config_t driving_settings_get(void) {
 xSemaphoreTake(guard,portMAX_DELAY);driving_config_t c=current;xSemaphoreGive(guard);return c;
}
esp_err_t driving_settings_apply(const cJSON *j,bool remote) {
 if(!cJSON_IsObject(j))return ESP_ERR_INVALID_ARG;
 xSemaphoreTake(guard,portMAX_DELAY);driving_config_t c=current;
 const cJSON *v=cJSON_GetObjectItemCaseSensitive(j,"version");
 if(v) {
  if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||v->valuedouble<1||v->valuedouble>UINT32_MAX||floor(v->valuedouble)!=v->valuedouble)goto invalid;
  if((uint32_t)v->valuedouble<=c.version){xSemaphoreGive(guard);return ESP_OK;}
  c.version=(uint32_t)v->valuedouble;
 } else {if(remote||c.version==UINT32_MAX)goto invalid;c.version++;}
 const char *fields[]={"accel_medium_mps2","accel_heavy_mps2","decel_medium_mps2","decel_heavy_mps2","turn_threshold_mps2"};
 float *dest[]={&c.accel_medium_mps2,&c.accel_heavy_mps2,&c.decel_medium_mps2,&c.decel_heavy_mps2,&c.turn_threshold_mps2};
 for(unsigned i=0;i<5;i++) {
  v=cJSON_GetObjectItemCaseSensitive(j,fields[i]);if(!v)continue;
  if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||fabs(v->valuedouble)>100)goto invalid;
  *dest[i]=(float)v->valuedouble;
 }
 v=cJSON_GetObjectItemCaseSensitive(j,"turn_min_speed_kph");
 if(v){if(!cJSON_IsNumber(v)||!isfinite(v->valuedouble)||floor(v->valuedouble)!=v->valuedouble||v->valuedouble<3||v->valuedouble>100)goto invalid;c.turn_min_speed_kph=(uint32_t)v->valuedouble;}
 v=cJSON_GetObjectItemCaseSensitive(j,"enabled");if(v){if(!cJSON_IsBool(v))goto invalid;c.enabled=cJSON_IsTrue(v);}
 v=cJSON_GetObjectItemCaseSensitive(j,"turn_axis_confirmed");if(v){if(!cJSON_IsBool(v))goto invalid;c.turn_axis_confirmed=cJSON_IsTrue(v);}
 // Reject misspelled and duplicate keys rather than silently accepting an ineffective setting.
 for(const cJSON *a=j->child;a;a=a->next) {
  bool known=!strcmp(a->string,"version")||!strcmp(a->string,"enabled")||!strcmp(a->string,"turn_axis_confirmed")||!strcmp(a->string,"turn_min_speed_kph");
  for(unsigned i=0;i<5;i++)if(!strcmp(a->string,fields[i]))known=true;
  if(!known)goto invalid;
  for(const cJSON *b=a->next;b;b=b->next)if(!strcmp(a->string,b->string))goto invalid;
 }
 if(!valid(&c))goto invalid;
 nvs_handle_t n;esp_err_t err=nvs_open("adas_drive",NVS_READWRITE,&n);
 if(err==ESP_OK){err=nvs_set_blob(n,"config",&c,sizeof(c));if(err==ESP_OK)err=nvs_commit(n);nvs_close(n);}
 if(err==ESP_OK)current=c;
 xSemaphoreGive(guard);return err;
invalid:xSemaphoreGive(guard);return ESP_ERR_INVALID_ARG;
}
cJSON *driving_settings_json(void) {
 driving_config_t c=driving_settings_get();cJSON *j=cJSON_CreateObject();
 cJSON_AddNumberToObject(j,"version",c.version);cJSON_AddBoolToObject(j,"enabled",c.enabled);cJSON_AddBoolToObject(j,"turn_axis_confirmed",c.turn_axis_confirmed);
 cJSON_AddNumberToObject(j,"accel_medium_mps2",c.accel_medium_mps2);cJSON_AddNumberToObject(j,"accel_heavy_mps2",c.accel_heavy_mps2);
 cJSON_AddNumberToObject(j,"decel_medium_mps2",c.decel_medium_mps2);cJSON_AddNumberToObject(j,"decel_heavy_mps2",c.decel_heavy_mps2);
 cJSON_AddNumberToObject(j,"turn_threshold_mps2",c.turn_threshold_mps2);cJSON_AddNumberToObject(j,"turn_min_speed_kph",c.turn_min_speed_kph);
 return j;
}
