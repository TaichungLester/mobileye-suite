#pragma once
#include "ota_policy.h"
#include "cJSON.h"
#include <stdio.h>
#include <math.h>
#define REMOTE_OTA_URL 384
typedef struct {
 char command_id[65],target_mac[18],version[32],url[REMOTE_OTA_URL],sha256[65],signature[513];
 uint32_t size,sequence;int64_t expires_time_ms;
} remote_ota_command_t;
static inline bool remote_ota_version_newer(const char *a,const char *b) {
 if(!ota_supported_version(a)||!ota_supported_version(b)) return false;
 unsigned x[3],y[3];if(sscanf(a,"%u.%u.%u",&x[0],&x[1],&x[2])!=3||sscanf(b,"%u.%u.%u",&y[0],&y[1],&y[2])!=3)return false;
 if(x[0]==0&&x[1]<4)return false;
 for(int i=0;i<3;i++){if(x[i]!=y[i])return x[i]>y[i];}return false;
}
static inline bool remote_ota_url_allowed(const char *s) {
 const char *prefix[]={"https://www.matificial.com/","https://matificial.com/","https://lestercubi.tailbd3f34.ts.net/"};
 bool host=false;for(unsigned i=0;i<3;i++)if(!strncmp(s,prefix[i],strlen(prefix[i])))host=true;
 if(!host)return false;
 for(const unsigned char *p=(const unsigned char*)s;*p;p++)if(*p<33||*p>126||*p=='#')return false;
 return true;
}
static inline bool remote_ota_string(const cJSON *j,const char *name,char *dst,size_t size) {
 const cJSON *v=cJSON_GetObjectItemCaseSensitive(j,name);
 if(!cJSON_IsString(v)||!v->valuestring[0]||strlen(v->valuestring)>=size)return false;
 for(const unsigned char *p=(const unsigned char*)v->valuestring;*p;p++)if(*p<33||*p>126)return false;
 strcpy(dst,v->valuestring);return true;
}
static inline bool remote_ota_parse(const cJSON *j,const char *mac,const char *current,int64_t now,remote_ota_command_t *out) {
 if(!cJSON_IsObject(j)||now<=0)return false;
 // Reject duplicate keys, not parser-dependent first/last-key interpretation.
 for(const cJSON *a=j->child;a;a=a->next)for(const cJSON *b=a->next;b;b=b->next)if(!strcmp(a->string,b->string))return false;
 remote_ota_command_t c={0};
 if(!remote_ota_string(j,"command_id",c.command_id,sizeof(c.command_id))||!remote_ota_string(j,"target_mac",c.target_mac,sizeof(c.target_mac))||
 !remote_ota_string(j,"version",c.version,sizeof(c.version))||!remote_ota_string(j,"url",c.url,sizeof(c.url))||
 !remote_ota_string(j,"sha256",c.sha256,sizeof(c.sha256))||!remote_ota_string(j,"signature",c.signature,sizeof(c.signature)))return false;
 for(const char *p=c.command_id;*p;p++)if(!((*p>='a'&&*p<='z')||(*p>='A'&&*p<='Z')||(*p>='0'&&*p<='9')||*p=='_'||*p=='-'))return false;
 if(strcmp(c.target_mac,mac)||!remote_ota_version_newer(c.version,current)||!remote_ota_url_allowed(c.url)||strlen(c.sha256)!=64||strlen(c.signature)!=512||!cJSON_IsTrue(cJSON_GetObjectItemCaseSensitive(j,"maintenance")))return false;
 for(int i=0;i<64;i++)if(!((c.sha256[i]>='0'&&c.sha256[i]<='9')||(c.sha256[i]>='a'&&c.sha256[i]<='f')))return false;
 const cJSON *size=cJSON_GetObjectItemCaseSensitive(j,"size"),*expires=cJSON_GetObjectItemCaseSensitive(j,"expires_time_ms"),*sequence=cJSON_GetObjectItemCaseSensitive(j,"sequence");
 if(!cJSON_IsNumber(sequence)||!isfinite(sequence->valuedouble)||sequence->valuedouble<1||sequence->valuedouble>UINT32_MAX||floor(sequence->valuedouble)!=sequence->valuedouble)return false;
 if(!cJSON_IsNumber(size)||size->valuedouble<288||size->valuedouble>0x300000||floor(size->valuedouble)!=size->valuedouble)return false;
 if(!cJSON_IsNumber(expires)||!isfinite(expires->valuedouble)||expires->valuedouble<=now||expires->valuedouble>now+86400000LL||floor(expires->valuedouble)!=expires->valuedouble)return false;
 c.size=(uint32_t)size->valuedouble;c.sequence=(uint32_t)sequence->valuedouble;c.expires_time_ms=(int64_t)expires->valuedouble;*out=c;return true;
}
static inline int remote_ota_canonical(const remote_ota_command_t *c,char *dst,size_t size) {
 int n=snprintf(dst,size,"ADAS-OTA-V1\n%s\n%lu\n%s\n%s\n%s\n%lu\n%s\n%lld\n1\n",c->command_id,(unsigned long)c->sequence,c->target_mac,c->version,c->url,(unsigned long)c->size,c->sha256,(long long)c->expires_time_ms);
 return n>0&&(size_t)n<size?n:-1;
}
