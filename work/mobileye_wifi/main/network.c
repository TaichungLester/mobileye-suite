#include "network.h"
#include "config.h"
#include "clock_service.h"
#include "record_store.h"
#include "cloud.h"
#include "ap_access.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdatomic.h>
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_random.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/queue.h"
#include "lwip/sockets.h"
#define CONNECTED 1
static EventGroupHandle_t events;
static QueueHandle_t commands;
static esp_netif_t *ap_netif;
static char mac_string[18],ap_name[20],token[17];
static atomic_bool setup_mode;
static atomic_uint link_generation;
static atomic_bool candidate_active;
static atomic_bool scanning;
static uint64_t candidate_started;
static app_config_t candidate;
static atomic_int candidate_result=ESP_ERR_INVALID_STATE;
extern const char setup_html_start[] asm("_binary_setup_html_start");
static void connect_configured(void) {
 wifi_config_t c={0};
 if(!scanning && esp_wifi_get_config(WIFI_IF_STA,&c)==ESP_OK && c.sta.ssid[0]) esp_wifi_connect();
}
bool network_connected(void) {return (xEventGroupGetBits(events)&CONNECTED)!=0;}
uint32_t network_generation(void) {return atomic_load(&link_generation);}
const char *network_mac(void) {return mac_string;}
const char *network_ap_name(void) {return ap_name;}
static void wifi_event(void *ctx,esp_event_base_t base,int32_t id,void *data) {
 (void)ctx;(void)data;
 if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_START) connect_configured();
 if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_DISCONNECTED) {xEventGroupClearBits(events,CONNECTED);atomic_fetch_add(&link_generation,1);connect_configured();}
 if(base==IP_EVENT&&id==IP_EVENT_STA_GOT_IP) {xEventGroupSetBits(events,CONNECTED);clock_start_sntp();}
}
static void enable_ap(void) {
 wifi_config_t ap={0};strcpy((char*)ap.ap.ssid,ap_name);ap.ap.ssid_len=strlen(ap_name);
 strcpy((char*)ap.ap.password,"adas123456");ap.ap.channel=1;ap.ap.max_connection=2;ap.ap.authmode=WIFI_AUTH_WPA2_PSK;
 ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_APSTA));ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP,&ap));setup_mode=true;
 ESP_LOGI("network","Setup AP %s, browse http://192.168.4.1 (BOOT held 3s reopens setup)",ap_name);
}
static void station(const app_config_t *c) {
 wifi_config_t s={0};strcpy((char*)s.sta.ssid,c->ssid);strcpy((char*)s.sta.password,c->password);
 s.sta.threshold.authmode=WIFI_AUTH_OPEN;s.sta.pmf_cfg.capable=true;
 esp_wifi_stop();xEventGroupClearBits(events,CONNECTED);esp_wifi_set_config(WIFI_IF_STA,&s);esp_wifi_start();
}
// Provisioning endpoints are reachable only on the AP interface, not the vehicle LAN.
static bool allowed(httpd_req_t *req,bool write) {
 struct sockaddr_storage addr={0};socklen_t len=sizeof(addr);esp_netif_ip_info_t ip;
 bool matches=false;
 if(setup_mode && esp_netif_get_ip_info(ap_netif,&ip)==ESP_OK &&
    getsockname(httpd_req_to_sockfd(req),(struct sockaddr*)&addr,&len)==0) {
  const uint8_t *ap=(const uint8_t*)&ip.ip.addr;
  if(addr.ss_family==AF_INET && len>=sizeof(struct sockaddr_in)) {
   const struct sockaddr_in *v4=(const struct sockaddr_in*)&addr;
   matches=ap_address_matches((const uint8_t*)&v4->sin_addr.s_addr,4,ap);
  }
#if CONFIG_LWIP_IPV6
  else if(addr.ss_family==AF_INET6 && len>=sizeof(struct sockaddr_in6)) {
   const struct sockaddr_in6 *v6=(const struct sockaddr_in6*)&addr;
   matches=ap_address_matches(v6->sin6_addr.s6_addr,16,ap);
  }
#endif
 }
 httpd_resp_set_hdr(req,"Cache-Control","no-store");
 if(!matches) {
  ESP_LOGW("network","Setup request denied: setup=%d socket_family=%d",(int)setup_mode,(int)addr.ss_family);
  httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"Setup is available on the device AP only");return false;
 }
 if(write) {char received[32];if(httpd_req_get_hdr_value_str(req,"X-Setup-Token",received,sizeof(received))!=ESP_OK||strcmp(received,token)) {
  httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"Invalid setup token");return false;}}
 return true;
}
static esp_err_t json_response(httpd_req_t *req,cJSON *j) {
 char *text=cJSON_PrintUnformatted(j);cJSON_Delete(j);if(!text) return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,"Out of memory");
 httpd_resp_set_type(req,"application/json");httpd_resp_set_hdr(req,"Cache-Control","no-store");esp_err_t err=httpd_resp_sendstr(req,text);free(text);return err;
}
static cJSON *body(httpd_req_t *req) {
 if(req->content_len<=0||req->content_len>2048) return NULL;
 char type[40];if(httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK||strncmp(type,"application/json",16)) return NULL;
 char text[2049];size_t pos=0;while(pos<req->content_len) {int n=httpd_req_recv(req,text+pos,req->content_len-pos);if(n<=0) return NULL;pos+=n;}text[pos]=0;
 return cJSON_ParseWithLength(text,pos+1);
}
static esp_err_t home(httpd_req_t *req) {if(!allowed(req,false)) return ESP_OK;httpd_resp_set_type(req,"text/html; charset=utf-8");httpd_resp_set_hdr(req,"Cache-Control","no-store");return httpd_resp_sendstr(req,setup_html_start);}
static esp_err_t get_config(httpd_req_t *req) {
 if(!allowed(req,false)) return ESP_OK;
 cJSON *j=config_public_json();cJSON_AddStringToObject(j,"mac",mac_string);cJSON_AddStringToObject(j,"setup_token",token);
 cJSON_AddBoolToObject(j,"connected",network_connected());cJSON_AddBoolToObject(j,"testing",candidate_active);
 cJSON_AddStringToObject(j,"wifi_test_result",candidate_result==ESP_OK?"saved":candidate_result==ESP_ERR_TIMEOUT?"failed":"idle");
 cJSON_AddBoolToObject(j,"time_valid",clock_epoch_ms()>0);
 store_stats_t s=cloud_live_stats();cJSON_AddNumberToObject(j,"pending_primary",s.pending[0]);cJSON_AddNumberToObject(j,"pending_secondary",s.pending[1]);
 return json_response(req,j);
}
static esp_err_t scan(httpd_req_t *req) {
 if(!allowed(req,false)) return ESP_OK;
 if(candidate_active) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Wait for connection test");
 bool paused=!network_connected();
 scanning=true;
 if(paused) {esp_wifi_disconnect();xEventGroupClearBits(events,CONNECTED);}
 wifi_scan_config_t scan_cfg={0};esp_err_t err=esp_wifi_scan_start(&scan_cfg,true);
 scanning=false;
 if(paused) connect_configured();
 if(err!=ESP_OK) return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,"Wi-Fi scan failed");
 uint16_t count=20;wifi_ap_record_t *list=calloc(count,sizeof(*list));if(!list) return ESP_ERR_NO_MEM;
 err=esp_wifi_scan_get_ap_records(&count,list);cJSON *j=cJSON_CreateArray();
 if(err==ESP_OK) for(int i=0;i<count;i++) {cJSON *a=cJSON_CreateObject();cJSON_AddStringToObject(a,"ssid",(char*)list[i].ssid);cJSON_AddNumberToObject(a,"rssi",list[i].rssi);cJSON_AddBoolToObject(a,"secured",list[i].authmode!=WIFI_AUTH_OPEN);cJSON_AddItemToArray(j,a);}
 free(list);return json_response(req,j);
}
static esp_err_t set_wifi(httpd_req_t *req) {
 if(!allowed(req,true)) return ESP_OK;
 cJSON *j=body(req);const cJSON *ssid=cJSON_GetObjectItemCaseSensitive(j,"ssid"),*pass=cJSON_GetObjectItemCaseSensitive(j,"password");
 if(!cJSON_IsString(ssid)||!ssid->valuestring[0]||strlen(ssid->valuestring)>32||!cJSON_IsString(pass)||strlen(pass->valuestring)>63||
 (strlen(pass->valuestring)>0&&strlen(pass->valuestring)<8)) {cJSON_Delete(j);return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid Wi-Fi credentials");}
 app_config_t c=config_get();strcpy(c.ssid,ssid->valuestring);strcpy(c.password,pass->valuestring);cJSON_Delete(j);
 if(candidate_active||xQueueSend(commands,&c,0)!=pdTRUE) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Connection test already running");
 return httpd_resp_sendstr(req,"{\"testing\":true}");
}
static esp_err_t set_config(httpd_req_t *req) {
 if(!allowed(req,true)) return ESP_OK;
 cJSON *j=body(req);if(!j) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid JSON");
 // Wi-Fi credentials require their separate tested-before-save path.
 if(cJSON_HasObjectItem(j,"ssid")||cJSON_HasObjectItem(j,"password")) {cJSON_Delete(j);return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Use /api/wifi");}
 esp_err_t err=config_apply_json(j,false);cJSON_Delete(j);
 if(err!=ESP_OK) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid config or NVS write failed");
 return json_response(req,config_public_json());
}
static void network_task(void *arg) {
 (void)arg;uint64_t held=0;bool boot_triggered=false;
 for(;;) {
  app_config_t next;
  if(xQueueReceive(commands,&next,pdMS_TO_TICKS(100))==pdTRUE) {candidate=next;candidate_active=true;candidate_result=ESP_ERR_INVALID_STATE;candidate_started=clock_mono_ms();station(&candidate);}
  if(candidate_active) {
   wifi_ap_record_t actual;
   if(network_connected()&&esp_wifi_sta_get_ap_info(&actual)==ESP_OK&&!strcmp((char*)actual.ssid,candidate.ssid)) {
    cJSON *j=cJSON_CreateObject();cJSON_AddStringToObject(j,"ssid",candidate.ssid);cJSON_AddStringToObject(j,"password",candidate.password);
    candidate_result=config_apply_json(j,false);cJSON_Delete(j);candidate_active=false;
    if(candidate_result!=ESP_OK) {app_config_t saved=config_get();station(&saved);}
   } else if(clock_mono_ms()-candidate_started>40000) {candidate_active=false;candidate_result=ESP_ERR_TIMEOUT;app_config_t saved=config_get();station(&saved);}
  }
  if(!gpio_get_level(GPIO_NUM_0)) {
   if(!held) {held=clock_mono_ms();ESP_LOGI("network","BOOT pressed GPIO0=0");}
   if(!boot_triggered&&clock_mono_ms()-held>=3000) {enable_ap();boot_triggered=true;}
  } else {
   if(held) ESP_LOGI("network","BOOT released after %llu ms",(unsigned long long)(clock_mono_ms()-held));
   held=0;boot_triggered=false;
  }
 }
}
esp_err_t network_init(void) {
 events=xEventGroupCreate();commands=xQueueCreate(1,sizeof(app_config_t));if(!events||!commands) return ESP_ERR_NO_MEM;
 ESP_ERROR_CHECK(esp_netif_init());ESP_ERROR_CHECK(esp_event_loop_create_default());
 esp_netif_create_default_wifi_sta();ap_netif=esp_netif_create_default_wifi_ap();
 wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();ESP_ERROR_CHECK(esp_wifi_init(&init));ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
 ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL));ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL));
 uint8_t mac[6];ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA,mac));
 snprintf(mac_string,sizeof(mac_string),"%02X:%02X:%02X:%02X:%02X:%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
 snprintf(ap_name,sizeof(ap_name),"ADAS_%02X%02X%02X",mac[3],mac[4],mac[5]);
 snprintf(token,sizeof(token),"%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random());
 ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
 app_config_t c=config_get();if(!c.ssid[0]) enable_ap();
 wifi_config_t s={0};strcpy((char*)s.sta.ssid,c.ssid);strcpy((char*)s.sta.password,c.password);ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&s));
 ESP_ERROR_CHECK(esp_wifi_start());
 gpio_config_t b={.pin_bit_mask=1ULL<<GPIO_NUM_0,.mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_ENABLE};ESP_ERROR_CHECK(gpio_config(&b));
 httpd_handle_t server;httpd_config_t h=HTTPD_DEFAULT_CONFIG();h.stack_size=8192;h.max_uri_handlers=8;h.recv_wait_timeout=5;
 ESP_ERROR_CHECK(httpd_start(&server,&h));
 const httpd_uri_t routes[]={
 {.uri="/",.method=HTTP_GET,.handler=home}, {.uri="/api/config",.method=HTTP_GET,.handler=get_config},
 {.uri="/api/config",.method=HTTP_POST,.handler=set_config}, {.uri="/api/scan",.method=HTTP_GET,.handler=scan},
 {.uri="/api/wifi",.method=HTTP_POST,.handler=set_wifi}};
 for(size_t i=0;i<sizeof(routes)/sizeof(routes[0]);i++) ESP_ERROR_CHECK(httpd_register_uri_handler(server,&routes[i]));
 return xTaskCreate(network_task,"network",6144,NULL,4,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
