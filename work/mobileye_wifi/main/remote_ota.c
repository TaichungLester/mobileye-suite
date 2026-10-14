#include "remote_ota.h"
#include "remote_ota_policy.h"
#include "web_ota.h"
#include "config.h"
#include "clock_service.h"
#include "network.h"
#include "esp_app_desc.h"
#include "esp_ota_ops.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_log.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/queue.h"
#include "mbedtls/pk.h"
#include "mbedtls/base64.h"
#include "mbedtls/sha256.h"
#include <stdlib.h>
#include <stdatomic.h>

extern const char ota_public_key_start[] asm("_binary_ota_public_key_pem_start");
typedef enum {R_IDLE,R_QUEUED,R_DOWNLOADING,R_PENDING_BOOT,R_SUCCESS,R_FAILED,R_ROLLED_BACK} remote_state_t;
static const char *states[]={"idle","queued","downloading","pending_boot","success","failed","rolled_back"};
typedef struct {uint32_t schema,sequence,state;bool enabled;char command_id[65],version[32],error[48];} remote_saved_t;
typedef struct {remote_ota_command_t command;unsigned site;char source[URL_LEN];} remote_job_t;
static remote_saved_t saved={.schema=1};
static SemaphoreHandle_t lock;
static QueueHandle_t queue;
static bool boot_check;
static atomic_bool ready;

static esp_err_t save_locked(const remote_saved_t *next) {
 nvs_handle_t n;esp_err_t err=nvs_open("adas_ota",NVS_READWRITE,&n);if(err!=ESP_OK)return err;
 err=nvs_set_blob(n,"state",next,sizeof(*next));if(err==ESP_OK)err=nvs_commit(n);nvs_close(n);
 if(err==ESP_OK)saved=*next;
 return err;
}
static remote_saved_t snapshot(void) {xSemaphoreTake(lock,portMAX_DELAY);remote_saved_t s=saved;xSemaphoreGive(lock);return s;}
static esp_err_t set_result(remote_state_t state,const char *error) {
 xSemaphoreTake(lock,portMAX_DELAY);remote_saved_t s=saved;s.state=state;snprintf(s.error,sizeof(s.error),"%s",error?error:"");
 esp_err_t err=save_locked(&s);xSemaphoreGive(lock);return err;
}
esp_err_t remote_ota_set_enabled(bool enabled) {
 if(!atomic_load(&ready))return ESP_ERR_INVALID_STATE;
 xSemaphoreTake(lock,portMAX_DELAY);remote_saved_t s=saved;
 if(s.state==R_PENDING_BOOT){xSemaphoreGive(lock);return ESP_ERR_INVALID_STATE;}
 if(s.enabled==enabled){xSemaphoreGive(lock);return ESP_OK;}
 s.enabled=enabled;esp_err_t err=save_locked(&s);xSemaphoreGive(lock);return err;
}
cJSON *remote_ota_info(void) {
 remote_saved_t s=atomic_load(&ready)?snapshot():(remote_saved_t){0};cJSON *j=cJSON_CreateObject();
 cJSON_AddStringToObject(j,"firmware_version",esp_app_get_description()->version);
 cJSON_AddBoolToObject(j,"enabled",s.enabled);cJSON_AddStringToObject(j,"state",states[s.state]);
 cJSON_AddNumberToObject(j,"sequence",s.sequence);cJSON_AddStringToObject(j,"command_id",s.command_id);
 cJSON_AddStringToObject(j,"target_version",s.version);cJSON_AddStringToObject(j,"error",s.error);
 return j;
}
static bool verify_signature(const remote_ota_command_t *c) {
 char message[768];int n=remote_ota_canonical(c,message,sizeof(message));if(n<0)return false;
 unsigned char digest[32],signature[384];size_t len=0;
 if(mbedtls_sha256((unsigned char*)message,n,digest,0)||mbedtls_base64_decode(signature,sizeof(signature),&len,(unsigned char*)c->signature,strlen(c->signature))||len!=384)return false;
 mbedtls_pk_context pk;mbedtls_pk_init(&pk);
 int err=mbedtls_pk_parse_public_key(&pk,(const unsigned char*)ota_public_key_start,strlen(ota_public_key_start)+1);
 if(!err)err=mbedtls_pk_verify(&pk,MBEDTLS_MD_SHA256,digest,sizeof(digest),signature,len);
 mbedtls_pk_free(&pk);return err==0;
}
void remote_ota_reply(const cJSON *reply,unsigned site,const char *reply_url) {
 if(!atomic_load(&ready)||!clock_network_synced()||site>1||!config_reply_is_douli(reply_url))return;
 app_config_t cfg=config_get();if(strcmp(cfg.endpoint[site],reply_url))return;
 remote_saved_t s=snapshot();if(!s.enabled||s.state==R_QUEUED||s.state==R_DOWNLOADING||s.state==R_PENDING_BOOT)return;
 const cJSON *ota=cJSON_GetObjectItemCaseSensitive(reply,"ota");if(!ota)return;
 remote_job_t job={.site=site};
 if(!remote_ota_parse(ota,network_mac(),esp_app_get_description()->version,clock_epoch_ms(),&job.command)||job.command.sequence<=s.sequence||!verify_signature(&job.command)) {
  ESP_LOGW("remote_ota","Update directive ignored: invalid/expired/untrusted/replayed");return;
 }
 strcpy(job.source,reply_url);
 xSemaphoreTake(lock,portMAX_DELAY);s=saved;
 if(!s.enabled||job.command.sequence<=s.sequence){xSemaphoreGive(lock);return;}
 s.sequence=job.command.sequence;s.state=R_QUEUED;strcpy(s.command_id,job.command.command_id);strcpy(s.version,job.command.version);s.error[0]=0;
 esp_err_t err=save_locked(&s);xSemaphoreGive(lock);
 if(err!=ESP_OK){ESP_LOGE("remote_ota","Could not persist directive; update not started");return;}
 if(xQueueSend(queue,&job,0)!=pdTRUE){set_result(R_FAILED,"queue_full");return;}
 ESP_LOGI("remote_ota","Signed maintenance command queued: sequence=%lu version=%s",(unsigned long)s.sequence,s.version);
}
static bool authorized(const remote_job_t *job,uint32_t gen) {
 app_config_t cfg=config_get();int64_t now=clock_epoch_ms();
 return snapshot().enabled&&clock_network_synced()&&network_connected()&&network_generation()==gen&&now>0&&now<job->command.expires_time_ms&&
  !strcmp(cfg.endpoint[job->site],job->source);
}
static const char *download(const remote_job_t *job) {
 const remote_ota_command_t *c=&job->command;const esp_partition_t *target=esp_ota_get_next_update_partition(NULL);
 if(!target||c->size>target->size)return "partition_size";
 esp_ota_img_states_t state;
 if(esp_ota_get_state_partition(esp_ota_get_running_partition(),&state)==ESP_OK&&state==ESP_OTA_IMG_PENDING_VERIFY)return "startup_unconfirmed";
 uint32_t gen=network_generation();if(!authorized(job,gen))return "not_authorized";
 esp_http_client_config_t h={.url=c->url,.timeout_ms=8000,.crt_bundle_attach=esp_crt_bundle_attach,.disable_auto_redirect=true,.buffer_size=1024};
 esp_http_client_handle_t client=esp_http_client_init(&h);if(!client)return "http_init";
 const char *error=NULL;esp_ota_handle_t handle=0;bool begun=false,ended=false;
 uint8_t *buffer=malloc(4096);mbedtls_sha256_context sha;mbedtls_sha256_init(&sha);
 if(!buffer){error="no_memory";goto done;}
 if(esp_http_client_open(client,0)!=ESP_OK){error="connect_failed";goto done;}
 int64_t length=esp_http_client_fetch_headers(client);
 if(esp_http_client_get_status_code(client)!=200||length!=c->size||esp_http_client_is_chunked_response(client)){error="http_status_or_size";goto done;}
 if(mbedtls_sha256_starts(&sha,0)){error="sha_init";goto done;}
 size_t received=0;uint64_t started=clock_mono_ms();
 while(received<c->size) {
  if(clock_mono_ms()-started>120000){error="download_timeout";break;}
  if(!authorized(job,gen)){error="cancelled_or_disconnected";break;}
  size_t want=received<WEB_OTA_PREFIX?WEB_OTA_PREFIX-received:c->size-received;if(want>4096)want=4096;
  int n=esp_http_client_read(client,(char*)buffer+(begun?0:received),want);
  if(n<=0){error="download_interrupted";break;}
  if(!begun) {
   received+=n;if(received<WEB_OTA_PREFIX)continue;
   char version[32];error=ota_validate_prefix(buffer,received,c->size,target->size,version);if(error){error="wrong_image_header";break;}
   if(strcmp(version,c->version)){error="version_mismatch";break;}
   if(esp_ota_begin(target,c->size,&handle)!=ESP_OK){error="flash_begin";break;}
   begun=true;
   if(mbedtls_sha256_update(&sha,buffer,received)||esp_ota_write(handle,buffer,received)!=ESP_OK){error="flash_write";break;}
  } else {
   if(mbedtls_sha256_update(&sha,buffer,n)||esp_ota_write(handle,buffer,n)!=ESP_OK){error="flash_write";break;}
   received+=n;
  }
 }
 if(!error) {
  unsigned char digest[32];char hex[65];
  if(mbedtls_sha256_finish(&sha,digest)){error="sha_finish";goto done;}
  for(int i=0;i<32;i++)snprintf(hex+i*2,3,"%02x",digest[i]);
  if(strcmp(hex,c->sha256)){error="sha256_mismatch";goto done;}
  if(!authorized(job,gen)){error="not_authorized";goto done;}
  ended=true;if(esp_ota_end(handle)!=ESP_OK){error="image_invalid";goto done;}
  if(set_result(R_PENDING_BOOT,"")!=ESP_OK){error="status_persist";goto done;}
  if(!authorized(job,gen)){error="not_authorized";goto done;}
  if(esp_ota_set_boot_partition(target)!=ESP_OK){error="boot_select";goto done;}
 }
done:
 if(error&&begun&&!ended)esp_ota_abort(handle);
 mbedtls_sha256_free(&sha);free(buffer);esp_http_client_close(client);esp_http_client_cleanup(client);return error;
}
static void remote_task(void *arg) {
 (void)arg;remote_job_t job;
 for(;;) {
  if(xQueueReceive(queue,&job,portMAX_DELAY)!=pdTRUE)continue;
  // Pending app cannot be replaced before its initial self-check completes.
  while(clock_mono_ms()<35000||web_ota_busy()) {
   if(!snapshot().enabled||clock_epoch_ms()>=job.command.expires_time_ms)break;
   vTaskDelay(pdMS_TO_TICKS(500));
  }
  if(!snapshot().enabled||clock_epoch_ms()>=job.command.expires_time_ms||!web_ota_claim()){set_result(R_FAILED,"cancelled_or_busy");continue;}
  if(set_result(R_DOWNLOADING,"")!=ESP_OK){web_ota_release();continue;}
  const char *error=download(&job);
  if(error){set_result(R_FAILED,error);web_ota_release();ESP_LOGW("remote_ota","Update failed: %s",error);}
  else {ESP_LOGI("remote_ota","Signed image verified; restarting in 2 seconds");web_ota_schedule_reboot();}
 }
}
void remote_ota_confirm_boot(void) {
 if(boot_check){boot_check=false;set_result(R_SUCCESS,"");}
}
esp_err_t remote_ota_init(void) {
 lock=xSemaphoreCreateMutex();queue=xQueueCreate(1,sizeof(remote_job_t));if(!lock||!queue)return ESP_ERR_NO_MEM;
 nvs_handle_t n;esp_err_t err=nvs_open("adas_ota",NVS_READWRITE,&n);if(err!=ESP_OK)return err;
 remote_saved_t s={0};size_t len=sizeof(s);err=nvs_get_blob(n,"state",&s,&len);nvs_close(n);
 if(err==ESP_OK) {
  if(len!=sizeof(s)||s.schema!=1||s.state>R_ROLLED_BACK||!memchr(s.command_id,0,sizeof(s.command_id))||!memchr(s.version,0,sizeof(s.version))||!memchr(s.error,0,sizeof(s.error)))return ESP_ERR_INVALID_STATE;
  saved=s;
 } else if(err!=ESP_ERR_NVS_NOT_FOUND)return err;
 if(saved.state==R_PENDING_BOOT) {
  if(!strcmp(saved.version,esp_app_get_description()->version))boot_check=true;
  else if(set_result(R_ROLLED_BACK,"version_not_booted")!=ESP_OK)return ESP_FAIL;
 } else if(saved.state==R_QUEUED||saved.state==R_DOWNLOADING) {
  if(set_result(R_FAILED,"interrupted_by_reboot")!=ESP_OK)return ESP_FAIL;
 }
 if(xTaskCreate(remote_task,"remote_ota",12288,NULL,2,NULL)!=pdPASS)return ESP_ERR_NO_MEM;
 atomic_store(&ready,true);return ESP_OK;
}
