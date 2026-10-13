#include <assert.h>
#include <stdio.h>
#include "../main/config.c"
static unsigned char saved[sizeof(app_config_t)];
static bool exists,fail_save;
static size_t saved_len=sizeof(saved);
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *n) {(void)name;(void)mode;*n=1;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t n,const char *key,void *dst,size_t *len) {(void)n;(void)key;if(!exists)return ESP_ERR_NOT_FOUND;assert(*len>=saved_len);memcpy(dst,saved,saved_len);*len=saved_len;return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t n,const char *key,const void *src,size_t len) {(void)n;(void)key;if(fail_save)return ESP_FAIL;assert(len==sizeof(saved));memcpy(saved,src,len);saved_len=len;exists=true;return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t n) {(void)n;return ESP_OK;}
void nvs_close(nvs_handle_t n) {(void)n;}
static esp_err_t apply(const char *text,bool remote) {cJSON *j=cJSON_Parse(text);assert(j);esp_err_t err=config_apply_json(j,remote);cJSON_Delete(j);return err;}
int main(void) {
 assert(config_init()==ESP_OK);assert(config_get().heartbeat_interval_sec==300);
 assert(apply("{\"version\":2,\"headway_threshold_sec\":1.2}",true)==ESP_OK);
 assert(config_get().threshold_ds==12);
 assert(apply("{\"version\":2,\"headway_threshold_sec\":1.4}",true)==ESP_OK);assert(config_get().threshold_ds==12);
 assert(apply("{\"version\":3,\"headway_threshold_sec\":1.25}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":3,\"heartbeat_interval_sec\":29}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":3,\"upload_interval_sec\":20.5}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":3,\"enabled_mask\":65535}",true)==ESP_ERR_INVALID_ARG);
 assert(config_get().version==2);
 puts("PASS version gating / fractional and out-of-range settings rejected atomically");
 assert(apply("{\"version\":3,\"ssid\":\"evil\",\"primary_url\":\"https://evil\",\"upload_enabled\":false}",true)==ESP_OK);
 assert(!config_get().ssid[0]&&config_get().upload_enabled);
 assert(strcmp(config_get().endpoint[0],"https://www.csbus.com.tw/Api_Adas_ScheTime.aspx")==0);
 puts("PASS remote credentials / destination / upload switch ignored");
 fail_save=true;assert(apply("{\"version\":4,\"headway_threshold_sec\":1.4}",true)!=ESP_OK);
 assert(config_get().threshold_ds==12&&config_get().version==3);fail_save=false;
 assert(apply("{\"ssid\":\"vehicle\",\"password\":\"12345678\"}",false)==ESP_OK);
 assert(config_get().version==4);assert(config_init()==ESP_OK);assert(strcmp(config_get().ssid,"vehicle")==0);
 cJSON *j=config_public_json();assert(!cJSON_HasObjectItem(j,"password"));cJSON_Delete(j);
 puts("PASS failed NVS write preserves running config / local credentials persist / no password echo");
 saved_len=524;assert(config_init()==ESP_OK);assert(strcmp(config_get().ssid,"vehicle")==0);assert(!config_get().vehicle_no[0]);
 assert(apply("{\"version\":5,\"vehicle_no\":\"ABC-1234\"}",true)==ESP_OK);
 assert(config_init()==ESP_OK);assert(!strcmp(config_get().vehicle_no,"ABC-1234"));
 assert(apply("{\"version\":5,\"vehicle_no\":\"OLD\"}",true)==ESP_OK);assert(!strcmp(config_get().vehicle_no,"ABC-1234"));
 assert(apply("{\"version\":6,\"vehicle_no\":123}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":6,\"vehicle_no\":\"BAD\\nNO\"}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":6,\"vehicle_no\":\"123456789012345678901234567890123\"}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":6,\"heartbeat_interval_sec\":301}",true)==ESP_OK);assert(!strcmp(config_get().vehicle_no,"ABC-1234"));
 assert(apply("{\"vehicle_no\":\"\"}",false)==ESP_OK);assert(!config_get().vehicle_no[0]);
 puts("PASS legacy config migration / remote vehicle persist / stale version / invalid / omission / clear");
 assert(apply("{\"version\":8,\"primary_upload_interval_sec\":10,\"secondary_upload_interval_sec\":60}",true)==ESP_OK);
 assert(config_get().upload_interval_sec==10&&config_get().secondary_upload_interval_sec==60);
 assert(config_init()==ESP_OK);assert(config_get().secondary_upload_interval_sec==60);
 assert(apply("{\"version\":9,\"secondary_upload_interval_sec\":4}",true)==ESP_ERR_INVALID_ARG);
 assert(apply("{\"version\":9,\"upload_interval_sec\":20,\"secondary_upload_interval_sec\":60}",true)==ESP_ERR_INVALID_ARG);
 assert(config_get().version==8&&config_get().secondary_upload_interval_sec==60);
 assert(apply("{\"version\":9,\"primary_upload_interval_sec\":15}",true)==ESP_OK);assert(config_get().secondary_upload_interval_sec==60);
 assert(apply("{\"version\":10,\"upload_interval_sec\":30}",true)==ESP_OK);
 assert(config_get().upload_interval_sec==30&&config_get().secondary_upload_interval_sec==30);
 saved_len=560;assert(config_init()==ESP_OK);assert(config_get().secondary_upload_interval_sec==30);
 puts("PASS dual-station periods / atomic invalid / omitted keeps value / legacy period migration");
 puts("ALL CONFIG TESTS PASSED");return 0;
}
