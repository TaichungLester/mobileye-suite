#include "admin_auth.h"
#include "admin_policy.h"
#include "nvs.h"
#include "esp_random.h"
#include "esp_timer.h"
#include "mbedtls/base64.h"
#include "mbedtls/pkcs5.h"
#include "mbedtls/md.h"
#include "mbedtls/platform_util.h"
#include <stdio.h>

#define ADMIN_DEFAULT_PASSWORD "admin123456"
typedef struct {uint32_t schema,iterations;uint8_t salt[16],hash[32];bool is_default;} admin_saved_t;
static admin_saved_t saved;
static admin_rate_t rate;
static char auth_realm[32];
static bool ready;
static int derive(const char *p,const admin_saved_t *s,uint8_t hash[32]) {
 return mbedtls_pkcs5_pbkdf2_hmac_ext(MBEDTLS_MD_SHA256,(const unsigned char*)p,strlen(p),s->salt,sizeof(s->salt),s->iterations,32,hash);
}
static esp_err_t save_password(const char *p) {
 admin_saved_t next={.schema=1,.iterations=10000,.is_default=!strcmp(p,ADMIN_DEFAULT_PASSWORD)};
 esp_fill_random(next.salt,sizeof(next.salt));
 if(derive(p,&next,next.hash))return ESP_FAIL;
 nvs_handle_t n;esp_err_t err=nvs_open("adas_admin",NVS_READWRITE,&n);
 if(err==ESP_OK){err=nvs_set_blob(n,"password",&next,sizeof(next));if(err==ESP_OK)err=nvs_commit(n);nvs_close(n);}
 if(err==ESP_OK)saved=next;
 mbedtls_platform_zeroize(&next,sizeof(next));return err;
}
esp_err_t admin_auth_init(const char *realm) {
 snprintf(auth_realm,sizeof(auth_realm),"%s",realm);
 nvs_handle_t n;esp_err_t err=nvs_open("adas_admin",NVS_READWRITE,&n);if(err!=ESP_OK)return err;
 size_t len=sizeof(saved);err=nvs_get_blob(n,"password",&saved,&len);nvs_close(n);
 if(err==ESP_ERR_NVS_NOT_FOUND)err=save_password(ADMIN_DEFAULT_PASSWORD);
 else if(err==ESP_OK&&(len!=sizeof(saved)||saved.schema!=1||saved.iterations!=10000))err=ESP_ERR_INVALID_STATE;
 if(err==ESP_OK)ready=true;
 return err;
}
bool admin_auth_is_default(void) {return ready&&saved.is_default;}
static bool password_matches(const char *p) {
 uint8_t hash[32];if(!ready||!p||!admin_password_valid(p))return false;
 bool good=!derive(p,&saved,hash)&&admin_constant_equal(hash,saved.hash,sizeof(hash));
 mbedtls_platform_zeroize(hash,sizeof(hash));return good;
}
static esp_err_t denied(httpd_req_t *req,bool limited) {
 httpd_resp_set_hdr(req,"Cache-Control","no-store");
 if(limited){httpd_resp_set_status(req,"429 Too Many Requests");httpd_resp_set_hdr(req,"Retry-After","60");}
 else {
  char challenge[96];snprintf(challenge,sizeof(challenge),"Basic realm=\"%s\", charset=\"UTF-8\"",auth_realm);
  httpd_resp_set_hdr(req,"WWW-Authenticate",challenge);httpd_resp_set_status(req,"401 Unauthorized");
 }
 httpd_resp_set_type(req,"text/plain; charset=utf-8");httpd_resp_set_hdr(req,"Connection","close");
 esp_err_t err=httpd_resp_sendstr(req,limited?"登入嘗試過多，請等待60秒":"請使用管理帳號登入");
 httpd_sess_trigger_close(req->handle,httpd_req_to_sockfd(req));return err;
}
bool admin_auth_allowed(httpd_req_t *req) {
 uint64_t now=esp_timer_get_time()/1000;
 if(!ready||!admin_rate_allowed(&rate,now)){denied(req,true);return false;}
 char header[160];unsigned char decoded[96]={0};size_t length=0;bool good=false;
 esp_err_t found=httpd_req_get_hdr_value_str(req,"Authorization",header,sizeof(header));
 if(found==ESP_OK&&!strncmp(header,"Basic ",6)&&
    mbedtls_base64_decode(decoded,sizeof(decoded)-1,&length,(unsigned char*)header+6,strlen(header+6))==0&&
    length>=6&&!memchr(decoded,0,length)&&!memcmp(decoded,"admin:",6)) {
  decoded[length]=0;good=password_matches((char*)decoded+6);
 }
 mbedtls_platform_zeroize(header,sizeof(header));mbedtls_platform_zeroize(decoded,sizeof(decoded));
 if(!good){if(found==ESP_OK)admin_rate_failure(&rate,now);denied(req,false);return false;}
 return true;
}
esp_err_t admin_auth_change(const char *old_password,const char *new_password) {
 if(!password_matches(old_password)||!new_password||!admin_password_valid(new_password))return ESP_ERR_INVALID_ARG;
 esp_err_t err=save_password(new_password);if(err==ESP_OK)memset(&rate,0,sizeof(rate));return err;
}
