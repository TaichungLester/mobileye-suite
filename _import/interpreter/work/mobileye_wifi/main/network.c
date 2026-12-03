#include "network.h"
#include "config.h"
#include "clock_service.h"
#include "record_store.h"
#include "cloud.h"
#include "ap_access.h"
#include "web_ota.h"
#include "remote_ota.h"
#include "admin_auth.h"
#include "admin_policy.h"
#include "gyro_diag.h"
#include "driving_settings.h"
#include "mdns.h"
#include "mbedtls/platform_util.h"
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
static esp_netif_t *ap_netif,*sta_netif;
static char mac_string[18],ap_name[20],token[33],hostname[24];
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
cJSON *network_status_json(void) {
 cJSON *j=cJSON_CreateObject();wifi_ap_record_t ap;esp_netif_ip_info_t ip;
 uint32_t generation=network_generation();
 if(network_connected()&&esp_wifi_sta_get_ap_info(&ap)==ESP_OK&&
    esp_netif_get_ip_info(sta_netif,&ip)==ESP_OK&&ip.ip.addr&&
    network_connected()&&generation==network_generation()) {
  char ssid[33],bssid[18],address[16];memcpy(ssid,ap.ssid,32);ssid[32]=0;
  snprintf(bssid,sizeof(bssid),"%02X:%02X:%02X:%02X:%02X:%02X",ap.bssid[0],ap.bssid[1],ap.bssid[2],ap.bssid[3],ap.bssid[4],ap.bssid[5]);
  snprintf(address,sizeof(address),IPSTR,IP2STR(&ip.ip));
  cJSON_AddStringToObject(j,"ssid",ssid);cJSON_AddStringToObject(j,"bssid",bssid);
  cJSON_AddStringToObject(j,"ip",address);cJSON_AddNumberToObject(j,"rssi_dbm",ap.rssi);
 } else {
  cJSON_AddNullToObject(j,"ssid");cJSON_AddNullToObject(j,"bssid");
  cJSON_AddNullToObject(j,"ip");cJSON_AddNullToObject(j,"rssi_dbm");
 }
 return j;
}
static void wifi_event(void *ctx,esp_event_base_t base,int32_t id,void *data) {
 (void)ctx;(void)data;
 if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_START) connect_configured();
 if(base==WIFI_EVENT&&id==WIFI_EVENT_STA_DISCONNECTED) {xEventGroupClearBits(events,CONNECTED);atomic_fetch_add(&link_generation,1);connect_configured();}
 if(base==IP_EVENT&&id==IP_EVENT_STA_GOT_IP) {
  xEventGroupSetBits(events,CONNECTED);clock_start_sntp();
  ip_event_got_ip_t *got=data;ESP_LOGI("network","LAN management http://" IPSTR "/ or http://%s.local/",IP2STR(&got->ip_info.ip),hostname);
 }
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
static size_t socket_address(const struct sockaddr_storage *s,uint8_t bytes[16]) {
 if(s->ss_family==AF_INET){memcpy(bytes,&((const struct sockaddr_in*)s)->sin_addr.s_addr,4);return 4;}
#if CONFIG_LWIP_IPV6
 if(s->ss_family==AF_INET6){memcpy(bytes,((const struct sockaddr_in6*)s)->sin6_addr.s6_addr,16);return 16;}
#endif
 return 0;
}
// AP or station IPv4 subnet / IPv6 link-local only, with Host validation.
static bool management_interface(httpd_req_t *req,char ip_string[16]) {
 struct sockaddr_storage local={0},peer={0};socklen_t ll=sizeof(local),pl=sizeof(peer);
 int fd=httpd_req_to_sockfd(req);
 if(getsockname(fd,(struct sockaddr*)&local,&ll)||getpeername(fd,(struct sockaddr*)&peer,&pl))return false;
 uint8_t l[16],p[16];size_t ln=socket_address(&local,l),pn=socket_address(&peer,p);
 esp_netif_t *netifs[]={ap_netif,sta_netif};bool enabled[]={setup_mode,network_connected()};
 for(int i=0;i<2;i++) {
  esp_netif_ip_info_t ip;
  if(!enabled[i]||esp_netif_get_ip_info(netifs[i],&ip)!=ESP_OK)continue;
  bool matches=admin_local_subnet(l,ln,p,pn,(const uint8_t*)&ip.ip.addr,(const uint8_t*)&ip.netmask.addr);
#if CONFIG_LWIP_IPV6
  esp_ip6_addr_t ip6;
  if(esp_netif_get_ip6_linklocal(netifs[i],&ip6)==ESP_OK)
   matches|=admin_link_local6(l,ln,p,pn,(const uint8_t*)ip6.addr);
#endif
  if(matches) {
   snprintf(ip_string,16,IPSTR,IP2STR(&ip.ip));return true;
  }
 }
 return false;
}
static bool allowed(httpd_req_t *req,bool write) {
 char ip[16],host[80];
 httpd_resp_set_hdr(req,"Cache-Control","no-store");
 httpd_resp_set_hdr(req,"X-Content-Type-Options","nosniff");httpd_resp_set_hdr(req,"X-Frame-Options","DENY");
 httpd_resp_set_hdr(req,"Referrer-Policy","no-referrer");
 if(!management_interface(req,ip)||httpd_req_get_hdr_value_str(req,"Host",host,sizeof(host))!=ESP_OK||!admin_host_matches(host,ip,hostname)) {
  httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"Management is available on the local network only");return false;
 }
 if(!admin_auth_allowed(req))return false;
 if(write) {
  char origin[96];size_t n=httpd_req_get_hdr_value_len(req,"Origin");
  if(n&&(httpd_req_get_hdr_value_str(req,"Origin",origin,sizeof(origin))!=ESP_OK||strncmp(origin,"http://",7)||!admin_host_matches(origin+7,ip,hostname))) {
   httpd_resp_send_err(req,HTTPD_403_FORBIDDEN,"Invalid request origin");return false;
  }
  char received[65];if(httpd_req_get_hdr_value_str(req,"X-Setup-Token",received,sizeof(received))!=ESP_OK||strlen(received)!=32||!admin_constant_equal(received,token,32)) {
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
static esp_err_t home(httpd_req_t *req) {
 if(!allowed(req,false))return ESP_OK;
 httpd_resp_set_type(req,"text/html; charset=utf-8");
 httpd_resp_set_hdr(req,"Content-Security-Policy","default-src 'self'; script-src 'self' 'unsafe-inline'; style-src 'self' 'unsafe-inline'; connect-src 'self'; frame-ancestors 'none'; base-uri 'none'; form-action 'self'");
 return httpd_resp_sendstr(req,setup_html_start);
}
static esp_err_t get_config(httpd_req_t *req) {
 if(!allowed(req,false)) return ESP_OK;
 cJSON *j=config_public_json();cJSON_AddStringToObject(j,"mac",mac_string);cJSON_AddStringToObject(j,"setup_token",token);
 cJSON_AddStringToObject(j,"management_hostname",hostname);
 cJSON_AddItemToObject(j,"wifi",network_status_json());
 cJSON_AddBoolToObject(j,"management_default_password",admin_auth_is_default());
 esp_netif_ip_info_t station_ip;char station_url[64]="";
 if(network_connected()&&esp_netif_get_ip_info(sta_netif,&station_ip)==ESP_OK)snprintf(station_url,sizeof(station_url),"http://" IPSTR "/",IP2STR(&station_ip.ip));
 cJSON_AddStringToObject(j,"management_lan_url",station_url);
 cJSON *ota=web_ota_info();cJSON *entry;
 cJSON_ArrayForEach(entry,ota) cJSON_AddItemToObject(j,entry->string,cJSON_Duplicate(entry,true));
 cJSON_Delete(ota);
 cJSON_AddItemToObject(j,"remote_ota",remote_ota_info());
 cJSON_AddItemToObject(j,"gyro_diagnostics",gyro_diag_info());
 cJSON_AddItemToObject(j,"driving_behavior",driving_settings_json());
 cJSON_AddBoolToObject(j,"connected",network_connected());cJSON_AddBoolToObject(j,"testing",candidate_active);
 cJSON_AddStringToObject(j,"wifi_test_result",candidate_result==ESP_OK?"saved":candidate_result==ESP_ERR_TIMEOUT?"failed":"idle");
 cJSON_AddBoolToObject(j,"time_valid",clock_epoch_ms()>0);
 store_stats_t s=cloud_live_stats();cJSON_AddNumberToObject(j,"pending_primary",s.pending[0]);cJSON_AddNumberToObject(j,"pending_secondary",s.pending[1]);
 return json_response(req,j);
}
static esp_err_t scan(httpd_req_t *req) {
 if(!allowed(req,false)) return ESP_OK;
 if(candidate_active||web_ota_busy()) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Wait for connection test or firmware update");
 bool paused=!network_connected();
 scanning=true;
 if(paused) {esp_wifi_disconnect();xEventGroupClearBits(events,CONNECTED);}
 wifi_scan_config_t scan_cfg={.show_hidden=true};esp_err_t err=esp_wifi_scan_start(&scan_cfg,true);
 scanning=false;
 if(paused) connect_configured();
 if(err!=ESP_OK) return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,"Wi-Fi scan failed");
 uint16_t count=20;wifi_ap_record_t *list=calloc(count,sizeof(*list));if(!list) return ESP_ERR_NO_MEM;
 err=esp_wifi_scan_get_ap_records(&count,list);cJSON *j=cJSON_CreateArray();
 if(err==ESP_OK) for(int i=0;i<count;i++) {cJSON *a=cJSON_CreateObject();cJSON_AddStringToObject(a,"ssid",(char*)list[i].ssid);cJSON_AddNumberToObject(a,"rssi",list[i].rssi);cJSON_AddBoolToObject(a,"secured",list[i].authmode!=WIFI_AUTH_OPEN);cJSON_AddItemToArray(j,a);}
 free(list);
 if(err!=ESP_OK){cJSON_Delete(j);return httpd_resp_send_err(req,HTTPD_500_INTERNAL_SERVER_ERROR,"Wi-Fi scan results unavailable; retry or enter SSID manually");}
 return json_response(req,j);
}
static esp_err_t set_wifi(httpd_req_t *req) {
 if(!allowed(req,true)) return ESP_OK;
 if(web_ota_busy()) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Firmware update running");
 cJSON *j=body(req);const cJSON *ssid=cJSON_GetObjectItemCaseSensitive(j,"ssid"),*pass=cJSON_GetObjectItemCaseSensitive(j,"password");
 if(!cJSON_IsString(ssid)||!ssid->valuestring[0]||strlen(ssid->valuestring)>32||!cJSON_IsString(pass)||strlen(pass->valuestring)>63||
 (strlen(pass->valuestring)>0&&strlen(pass->valuestring)<8)) {cJSON_Delete(j);return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid Wi-Fi credentials");}
 app_config_t c=config_get();strcpy(c.ssid,ssid->valuestring);strcpy(c.password,pass->valuestring);cJSON_Delete(j);
 if(candidate_active||xQueueSend(commands,&c,0)!=pdTRUE) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Connection test already running");
 return httpd_resp_sendstr(req,"{\"testing\":true}");
}
static esp_err_t set_config(httpd_req_t *req) {
 if(!allowed(req,true)) return ESP_OK;
 if(web_ota_busy()) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Firmware update running");
 cJSON *j=body(req);if(!j) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid JSON");
 const cJSON *drive=cJSON_GetObjectItemCaseSensitive(j,"driving_behavior");
 if(drive) {
  esp_err_t drive_err=cJSON_GetArraySize(j)==1?driving_settings_apply(drive,false):ESP_ERR_INVALID_ARG;
  cJSON_Delete(j);
  if(drive_err!=ESP_OK)return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid driving_behavior; send it separately");
  return json_response(req,driving_settings_json());
 }
 // Wi-Fi credentials require their separate tested-before-save path.
 if(cJSON_HasObjectItem(j,"ssid")||cJSON_HasObjectItem(j,"password")) {cJSON_Delete(j);return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Use /api/wifi");}
 esp_err_t err=config_apply_json(j,false);cJSON_Delete(j);
 if(err!=ESP_OK) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Invalid config or NVS write failed");
 return json_response(req,config_public_json());
}
static esp_err_t upload_firmware(httpd_req_t *req) {
 if(!allowed(req,true)) return ESP_OK;
 if(candidate_active||scanning||uxQueueMessagesWaiting(commands)) return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Wait for Wi-Fi test or scan to finish");
 return web_ota_upload(req);
}
static esp_err_t set_remote_ota(httpd_req_t *req) {
 if(!allowed(req,true))return ESP_OK;
 cJSON *j=body(req);const cJSON *enabled=cJSON_GetObjectItemCaseSensitive(j,"enabled");
 if(!cJSON_IsBool(enabled)){cJSON_Delete(j);return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Boolean enabled required");}
 esp_err_t err=remote_ota_set_enabled(cJSON_IsTrue(enabled));cJSON_Delete(j);
 if(err!=ESP_OK)return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Could not save OTA authorization or reboot already committed");
 return json_response(req,remote_ota_info());
}
static esp_err_t set_admin_password(httpd_req_t *req) {
 if(!allowed(req,true))return ESP_OK;
 if(web_ota_busy())return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Wait for firmware update");
 cJSON *j=body(req);const cJSON *old=cJSON_GetObjectItemCaseSensitive(j,"old_password"),*next=cJSON_GetObjectItemCaseSensitive(j,"new_password");
 esp_err_t err=ESP_ERR_INVALID_ARG;
 if(cJSON_IsString(old)&&cJSON_IsString(next))err=admin_auth_change(old->valuestring,next->valuestring);
 if(cJSON_IsString(old))mbedtls_platform_zeroize(old->valuestring,strlen(old->valuestring));
 if(cJSON_IsString(next))mbedtls_platform_zeroize(next->valuestring,strlen(next->valuestring));
 cJSON_Delete(j);
 if(err!=ESP_OK)return httpd_resp_send_err(req,HTTPD_400_BAD_REQUEST,"Old password incorrect, new password invalid, or NVS write failed");
 snprintf(token,sizeof(token),"%08lx%08lx%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random());
 return httpd_resp_sendstr(req,"{\"ok\":true,\"reload_required\":true}");
}
static void network_task(void *arg) {
 (void)arg;uint64_t held=0;bool boot_triggered=false;
 for(;;) {
  web_ota_tick();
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
   if(!web_ota_busy()&&!boot_triggered&&clock_mono_ms()-held>=3000) {enable_ap();boot_triggered=true;}
  } else {
   if(held) ESP_LOGI("network","BOOT released after %llu ms",(unsigned long long)(clock_mono_ms()-held));
   held=0;boot_triggered=false;
  }
 }
}
esp_err_t network_init(void) {
 events=xEventGroupCreate();commands=xQueueCreate(1,sizeof(app_config_t));if(!events||!commands) return ESP_ERR_NO_MEM;
 ESP_ERROR_CHECK(esp_netif_init());ESP_ERROR_CHECK(esp_event_loop_create_default());
 sta_netif=esp_netif_create_default_wifi_sta();ap_netif=esp_netif_create_default_wifi_ap();
 wifi_init_config_t init=WIFI_INIT_CONFIG_DEFAULT();ESP_ERROR_CHECK(esp_wifi_init(&init));ESP_ERROR_CHECK(esp_wifi_set_storage(WIFI_STORAGE_RAM));
 ESP_ERROR_CHECK(esp_event_handler_register(WIFI_EVENT,ESP_EVENT_ANY_ID,wifi_event,NULL));ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT,IP_EVENT_STA_GOT_IP,wifi_event,NULL));
 uint8_t mac[6];ESP_ERROR_CHECK(esp_wifi_get_mac(WIFI_IF_STA,mac));
 snprintf(mac_string,sizeof(mac_string),"%02X:%02X:%02X:%02X:%02X:%02X",mac[0],mac[1],mac[2],mac[3],mac[4],mac[5]);
 snprintf(ap_name,sizeof(ap_name),"ADAS_%02X%02X%02X",mac[3],mac[4],mac[5]);
 snprintf(hostname,sizeof(hostname),"adas-%02x%02x%02x",mac[3],mac[4],mac[5]);
 snprintf(token,sizeof(token),"%08lx%08lx%08lx%08lx",(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random(),(unsigned long)esp_random());
 ESP_ERROR_CHECK(esp_netif_set_hostname(sta_netif,hostname));
 ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
 // Boot only as a station. Setup AP is opened exclusively by holding BOOT.
 app_config_t c=config_get();
 wifi_config_t s={0};strcpy((char*)s.sta.ssid,c.ssid);strcpy((char*)s.sta.password,c.password);ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA,&s));
 ESP_ERROR_CHECK(esp_wifi_start());
 ESP_ERROR_CHECK(admin_auth_init(ap_name));
 esp_err_t mdns_error=mdns_init();
 if(mdns_error==ESP_OK){mdns_hostname_set(hostname);mdns_instance_name_set(ap_name);mdns_service_add(NULL,"_http","_tcp",80,NULL,0);}
 else ESP_LOGW("network","mDNS unavailable; use router-assigned IPv4 address");
 gpio_config_t b={.pin_bit_mask=1ULL<<GPIO_NUM_0,.mode=GPIO_MODE_INPUT,.pull_up_en=GPIO_PULLUP_ENABLE};ESP_ERROR_CHECK(gpio_config(&b));
 httpd_handle_t server;httpd_config_t h=HTTPD_DEFAULT_CONFIG();h.stack_size=8192;h.max_uri_handlers=12;h.recv_wait_timeout=5;
 ESP_ERROR_CHECK(httpd_start(&server,&h));
 const httpd_uri_t routes[]={
 {.uri="/",.method=HTTP_GET,.handler=home}, {.uri="/api/config",.method=HTTP_GET,.handler=get_config},
 {.uri="/api/config",.method=HTTP_POST,.handler=set_config}, {.uri="/api/scan",.method=HTTP_GET,.handler=scan},
 {.uri="/api/wifi",.method=HTTP_POST,.handler=set_wifi},
 {.uri="/api/firmware",.method=HTTP_POST,.handler=upload_firmware},
 {.uri="/api/remote-ota",.method=HTTP_POST,.handler=set_remote_ota},
 {.uri="/api/admin/password",.method=HTTP_POST,.handler=set_admin_password}};
 for(size_t i=0;i<sizeof(routes)/sizeof(routes[0]);i++) ESP_ERROR_CHECK(httpd_register_uri_handler(server,&routes[i]));
 return xTaskCreate(network_task,"network",6144,NULL,4,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
