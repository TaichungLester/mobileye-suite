#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "../main/driving_settings.c"
static driving_config_t disk,staged;
static bool exists,fail_set,fail_commit;
static unsigned writes;
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *n) {
 (void)mode;assert(!strcmp(name,"adas_drive"));*n=1;return ESP_OK;
}
esp_err_t nvs_get_blob(nvs_handle_t n,const char *key,void *dst,size_t *len) {
 (void)n;assert(!strcmp(key,"config"));if(!exists)return ESP_ERR_NOT_FOUND;
 assert(*len>=sizeof(disk));memcpy(dst,&disk,sizeof(disk));*len=sizeof(disk);return ESP_OK;
}
esp_err_t nvs_set_blob(nvs_handle_t n,const char *key,const void *src,size_t len) {
 (void)n;assert(!strcmp(key,"config"));assert(len==sizeof(staged));if(fail_set)return ESP_FAIL;
 memcpy(&staged,src,len);writes++;return ESP_OK;
}
esp_err_t nvs_commit(nvs_handle_t n) {(void)n;if(fail_commit)return ESP_FAIL;disk=staged;exists=true;return ESP_OK;}
void nvs_close(nvs_handle_t n){(void)n;}
static esp_err_t apply(const char *text,bool remote) {
 cJSON *j=cJSON_Parse(text);assert(j);esp_err_t err=driving_settings_apply(j,remote);cJSON_Delete(j);return err;
}
int main(void) {
 assert(driving_settings_init()==ESP_OK);driving_config_t c=driving_settings_get();
 assert(c.version==0&&c.enabled&&!c.turn_axis_confirmed&&c.turn_threshold_mps2==1);
 assert(apply("{\"turn_axis_confirmed\":true}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":1,\"turn_axis_confirmed\":true,\"turn_threshold_mps2\":1}",true)==ESP_OK);
 assert(driving_settings_get().turn_axis_confirmed&&writes==1);
 assert(apply("{\"version\":1,\"enabled\":false}",true)==ESP_OK&&writes==1&&driving_settings_get().enabled);
 const char *bad[]={
 "{\"version\":2,\"turn_threshold_mps2\":0}",
 "{\"version\":2,\"turn_threshold_mps2\":null}",
 "{\"version\":2,\"enabled\":1}",
 "{\"version\":2,\"turn_min_speed_kph\":10.5}",
 "{\"version\":2,\"accel_medium_mps2\":3,\"accel_heavy_mps2\":2}",
 "{\"version\":2,\"unknown\":5}",
 "{\"version\":2,\"version\":3}",
 "{\"version\":-1}","{\"version\":4294967296}"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++)assert(apply(bad[i],true)==ESP_ERR_INVALID_ARG);
 assert(writes==1&&driving_settings_get().version==1);
 fail_set=true;assert(apply("{\"version\":2,\"enabled\":false}",true)==ESP_FAIL);fail_set=false;
 fail_commit=true;assert(apply("{\"version\":2,\"enabled\":false}",true)==ESP_FAIL);fail_commit=false;
 assert(driving_settings_get().version==1&&driving_settings_get().enabled);
 assert(driving_settings_init()==ESP_OK);assert(driving_settings_get().turn_axis_confirmed);
 assert(apply("{\"enabled\":false}",false)==ESP_OK);
 assert(driving_settings_get().version==2&&!driving_settings_get().enabled);
 cJSON *j=driving_settings_json();assert(cJSON_IsFalse(cJSON_GetObjectItem(j,"enabled")));cJSON_Delete(j);
 puts("PASS driving settings independent NVS / default yaw gate / partial update / version / atomic rejection / persistence");return 0;
}
