#include <assert.h>
#include <stdio.h>
#define ADAS_FACTORY_WIFI_SSID "test-factory-ap"
#define ADAS_FACTORY_WIFI_PASSWORD "test-factory-password"
#include "../main/config.c"
static unsigned char saved[sizeof(app_config_t)];
static bool exists,fail_save;
static size_t saved_len=sizeof(saved);
static unsigned writes;
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *n) {(void)name;(void)mode;*n=1;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t n,const char *key,void *dst,size_t *len) {(void)n;(void)key;if(!exists)return ESP_ERR_NOT_FOUND;assert(*len>=saved_len);memcpy(dst,saved,saved_len);*len=saved_len;return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t n,const char *key,const void *src,size_t len) {(void)n;(void)key;if(fail_save)return ESP_FAIL;assert(len==sizeof(saved));memcpy(saved,src,len);saved_len=len;exists=true;writes++;return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t n) {(void)n;return ESP_OK;}
void nvs_close(nvs_handle_t n) {(void)n;}
static esp_err_t apply(const char *text,bool remote) {cJSON *j=cJSON_Parse(text);assert(j);esp_err_t err=config_apply_json(j,remote);cJSON_Delete(j);return err;}
static esp_err_t reply(const char *text,unsigned site,const char *url) {cJSON *j=cJSON_Parse(text);assert(j);esp_err_t err=config_apply_reply(j,site,url);cJSON_Delete(j);return err;}
int main(void) {
 assert(config_init()==ESP_OK);assert(config_get().heartbeat_interval_sec==300);
 assert(!strcmp(config_get().ssid,ADAS_FACTORY_WIFI_SSID));
 assert(!strcmp(config_get().password,ADAS_FACTORY_WIFI_PASSWORD));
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
 assert(!strcmp(config_get().ssid,ADAS_FACTORY_WIFI_SSID)&&config_get().upload_enabled);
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
 const char *cs="https://www.csbus.com.tw/Api_Adas_ScheTime.aspx",*dl="https://www.matificial.com/Api_Adas_ScheTime.aspx";
 assert(reply("{\"sample_rate\":10,\"car_no\":\"WRONG\",\"diagno_rate\":999}",0,cs)==ESP_OK);
 assert(config_get().upload_interval_sec==10&&config_get().secondary_upload_interval_sec==30&&config_get().heartbeat_interval_sec==301&&config_get().vehicle_no[0]==0);
 assert(reply("{\"sample_rate\":60,\"car_no\":\"TEST-1234\",\"diagno_rate\":660}",1,dl)==ESP_OK);
 assert(config_get().upload_interval_sec==10&&config_get().secondary_upload_interval_sec==60&&config_get().heartbeat_interval_sec==660&&!strcmp(config_get().vehicle_no,"TEST-1234"));
 unsigned before=writes;uint32_t ver=config_get().version;
 assert(reply("{\"sample_rate\":60,\"car_no\":\"TEST-1234\",\"diagno_rate\":660}",1,dl)==ESP_OK);
 assert(writes==before&&config_get().version==ver);
 assert(reply("{\"sample_rate\":null,\"car_no\":\"   \",\"diagno_rate\":0}",1,dl)==ESP_OK);assert(writes==before);
 assert(reply("{\"sample_rate\":2.5,\"car_no\":null,\"diagno_rate\":\"660\"}",1,dl)==ESP_OK);assert(writes==before);
 assert(reply("{\"car_no\":\"A\\nB\",\"diagno_rate\":3601}",1,dl)==ESP_OK);assert(writes==before);
 assert(reply("{\"sample_rate\":30,\"diagno_rate\":-1}",1,dl)==ESP_OK);assert(config_get().secondary_upload_interval_sec==30&&config_get().heartbeat_interval_sec==660);
 fail_save=true;assert(reply("{\"sample_rate\":50}",1,dl)==ESP_FAIL);fail_save=false;assert(config_get().secondary_upload_interval_sec==30);
 assert(reply("{\"sample_rate\":50}",1,"https://wrong.example/")==ESP_OK);assert(config_get().secondary_upload_interval_sec==30);
 assert(config_init()==ESP_OK);assert(!strcmp(config_get().vehicle_no,"TEST-1234")&&config_get().heartbeat_interval_sec==660);
 puts("PASS actual vendor replies / owner permission / bypass missing null empty invalid / unchanged no NVS write / save failure / persist");
 puts("ALL CONFIG TESTS PASSED");return 0;
}
