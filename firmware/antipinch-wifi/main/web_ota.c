#include "web_ota.h"
#include "ota_policy.h"
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include "esp_app_desc.h"
#include "esp_app_format.h"
#include "esp_ota_ops.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "esp_log.h"
#include "driver/twai.h"

_Static_assert(sizeof(esp_image_header_t)+sizeof(esp_image_segment_header_t)+sizeof(esp_app_desc_t)==WEB_OTA_PREFIX,"OTA header layout changed");
static atomic_bool busy,reboot_ready;
static int64_t reboot_at;
static const char *state="idle";
static char uploaded_version[32];
bool web_ota_busy(void) {return atomic_load(&busy);}
bool web_ota_claim(void) {return !atomic_exchange(&busy,true);}
void web_ota_release(void) {atomic_store(&busy,false);}
void web_ota_schedule_reboot(void) {reboot_at=esp_timer_get_time()+2000000;atomic_store(&reboot_ready,true);}
cJSON *web_ota_info(void) {
 cJSON *j=cJSON_CreateObject();const esp_partition_t *p=esp_ota_get_next_update_partition(NULL);
 cJSON_AddStringToObject(j,"firmware_version",esp_app_get_description()->version);
 cJSON_AddNumberToObject(j,"ota_max_bytes",p?p->size:0);
 cJSON_AddStringToObject(j,"ota_state",state);
 cJSON_AddBoolToObject(j,"ota_busy",web_ota_busy());
 cJSON_AddStringToObject(j,"ota_uploaded_version",uploaded_version);
 return j;
}
static esp_err_t reject(httpd_req_t *req,const char *status,const char *message) {
 state="failed";atomic_store(&busy,false);
 httpd_resp_set_status(req,status);httpd_resp_set_type(req,"text/plain; charset=utf-8");
 // Do not reuse a socket with an unread binary body after early rejection.
 httpd_resp_set_hdr(req,"Connection","close");
 esp_err_t sent=httpd_resp_sendstr(req,message);
 httpd_sess_trigger_close(req->handle,httpd_req_to_sockfd(req));return sent;
}
esp_err_t web_ota_upload(httpd_req_t *req) {
 if(atomic_exchange(&busy,true)) {
  httpd_resp_set_status(req,"409 Conflict");esp_err_t sent=httpd_resp_sendstr(req,"Firmware update already running");
  httpd_sess_trigger_close(req->handle,httpd_req_to_sockfd(req));return sent;
 }
 state="receiving";uploaded_version[0]=0;
 char type[48];const esp_partition_t *target=esp_ota_get_next_update_partition(NULL);
 if(httpd_req_get_hdr_value_str(req,"Content-Type",type,sizeof(type))!=ESP_OK||strcmp(type,"application/octet-stream"))
  return reject(req,"400 Bad Request","Upload the raw application .bin, not multipart/form-data");
 if(!target||target==esp_ota_get_running_partition()||req->content_len<WEB_OTA_PREFIX||req->content_len>target->size)
  return reject(req,"400 Bad Request","Firmware size exceeds the inactive OTA partition or is too small");
 esp_ota_img_states_t running_state;
 if(esp_ota_get_state_partition(esp_ota_get_running_partition(),&running_state)==ESP_OK&&running_state==ESP_OTA_IMG_PENDING_VERIFY)
  return reject(req,"409 Conflict","Wait for the 30-second startup self-check before updating again");
 uint8_t *buffer=malloc(4096);if(!buffer) return reject(req,"500 Internal Server Error","Out of memory");
 esp_ota_handle_t handle=0;bool begun=false;size_t received=0;unsigned timeouts=0;
 int64_t started=esp_timer_get_time();const char *error=NULL;const char *status="400 Bad Request";
 while(received<req->content_len) {
  if(esp_timer_get_time()-started>120000000) {error="Upload exceeded 120 seconds";break;}
  size_t want=received<WEB_OTA_PREFIX?WEB_OTA_PREFIX-received:req->content_len-received;
  if(want>4096) want=4096;
  int n=httpd_req_recv(req,(char*)buffer+(begun?0:received),want);
  if(n==HTTPD_SOCK_ERR_TIMEOUT&&++timeouts<3) continue;
  if(n<=0) {error="Upload interrupted or timed out; old firmware remains active";break;}
  timeouts=0;
  if(!begun) {
   received+=n;if(received<WEB_OTA_PREFIX) continue;
   error=ota_validate_prefix(buffer,received,req->content_len,target->size,uploaded_version);if(error) break;
   if(esp_ota_begin(target,req->content_len,&handle)!=ESP_OK) {error="Cannot start OTA write";status="500 Internal Server Error";break;}
   begun=true;
   if(esp_ota_write(handle,buffer,received)!=ESP_OK) {error="OTA header write failed";status="500 Internal Server Error";break;}
  } else {
   if(esp_ota_write(handle,buffer,n)!=ESP_OK) {error="OTA write failed";status="500 Internal Server Error";break;}
   received+=n;
  }
 }
 free(buffer);
 if(error) {if(begun) esp_ota_abort(handle);return reject(req,status,error);}
 state="verifying";
 // Checks segments, chip compatibility, image checksum and appended SHA256.
 // This is integrity checking, NOT authentication/signature verification.
 if(esp_ota_end(handle)!=ESP_OK) return reject(req,"400 Bad Request","Image verification failed; old firmware remains active");
 if(esp_ota_set_boot_partition(target)!=ESP_OK) return reject(req,"500 Internal Server Error","Could not select new firmware; old firmware remains active");
 state="rebooting";
 ESP_LOGI("web_ota","Verified version=%s bytes=%u; restarting",uploaded_version,(unsigned)received);
 httpd_resp_set_type(req,"application/json");
 esp_err_t sent=httpd_resp_sendstr(req,"{\"ok\":true,\"rebooting\":true}");
 web_ota_schedule_reboot();
 return sent;
}
void web_ota_tick(void) {
 if(atomic_load(&reboot_ready)&&esp_timer_get_time()>=reboot_at) esp_restart();
}
void web_ota_health_confirm(void) {
 const esp_partition_t *running=esp_ota_get_running_partition();esp_ota_img_states_t s;
 if(esp_ota_get_state_partition(running,&s)==ESP_OK&&s==ESP_OTA_IMG_PENDING_VERIFY) {
  twai_status_info_t can;
  // Do not depend on Internet, a connected tablet, or incoming CAN frames.
  // Failed mandatory initialization already aborts; require the main loop and driver to run.
  if(twai_get_status_info(&can)!=ESP_OK) {
   ESP_LOGE("web_ota","Startup self-check failed; requesting rollback");
   ESP_ERROR_CHECK(esp_ota_mark_app_invalid_rollback_and_reboot());return;
  }
  ESP_ERROR_CHECK(esp_ota_mark_app_valid_cancel_rollback());
  ESP_LOGI("web_ota","Startup self-check passed; OTA version confirmed");
 }
}
