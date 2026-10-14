#include "../main/remote_ota_policy.h"
#include <assert.h>
#include <stdio.h>
static const char *mac="28:84:85:56:8A:EC";
static cJSON *manifest(void) {
 cJSON *j=cJSON_CreateObject();cJSON_AddStringToObject(j,"command_id","test_1");cJSON_AddNumberToObject(j,"sequence",1);
 cJSON_AddStringToObject(j,"target_mac",mac);cJSON_AddStringToObject(j,"version","0.4.1");
 cJSON_AddStringToObject(j,"url","https://lestercubi.tailbd3f34.ts.net/firmware/test.bin");cJSON_AddNumberToObject(j,"size",10000);
 cJSON_AddStringToObject(j,"sha256","0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
 cJSON_AddNumberToObject(j,"expires_time_ms",2000000);cJSON_AddBoolToObject(j,"maintenance",true);
 char sig[513];memset(sig,'A',512);sig[512]=0;cJSON_AddStringToObject(j,"signature",sig);return j;
}
static bool parse(cJSON *j) {remote_ota_command_t c;return remote_ota_parse(j,mac,"0.4.0",1000000,&c);}
static void replace(cJSON *j,const char *k,cJSON *v) {cJSON_ReplaceItemInObjectCaseSensitive(j,k,v);}
int main(int argc,char **argv) {
 cJSON *j=manifest();remote_ota_command_t c;assert(parse(j));assert(remote_ota_parse(j,mac,"0.4.0",1000000,&c));
 char text[768];assert(remote_ota_canonical(&c,text,sizeof(text))>0);assert(strstr(text,"test_1\n1\n28:84:85:56:8A:EC\n0.4.1\n"));
 assert(!remote_ota_parse(j,mac,"0.4.0",0,&c));assert(!remote_ota_parse(j,"AA:BB:CC:DD:EE:FF","0.4.0",1000000,&c));
 assert(!remote_ota_parse(j,mac,"0.4.1",1000000,&c));assert(!remote_ota_parse(j,mac,"0.5.0",1000000,&c));
 assert(!remote_ota_parse(j,mac,"0.4.0",2000000,&c));
 replace(j,"maintenance",cJSON_CreateBool(false));assert(!parse(j));replace(j,"maintenance",cJSON_CreateBool(true));
 replace(j,"sequence",cJSON_CreateNumber(1.5));assert(!parse(j));replace(j,"sequence",cJSON_CreateNumber(0));assert(!parse(j));replace(j,"sequence",cJSON_CreateNumber(1));
 replace(j,"size",cJSON_CreateNumber(0x300001));assert(!parse(j));replace(j,"size",cJSON_CreateNumber(10000));
 const char *bad[]={"http://www.matificial.com/a","https://www.matificial.com.evil/a","https://www.matificial.com@evil/a","https://www.matificial.com:443/a","https://evil/a","https://lestercubi.tailbd3f34.ts.net/a#fragment","https://www.matificial.com/a b"};
 for(unsigned i=0;i<sizeof(bad)/sizeof(bad[0]);i++){replace(j,"url",cJSON_CreateString(bad[i]));assert(!parse(j));}
 replace(j,"url",cJSON_CreateString("https://www.matificial.com/firmware/x.bin"));assert(parse(j));
 cJSON_AddNumberToObject(j,"size",10000);assert(!parse(j));cJSON_Delete(j);
 assert(!remote_ota_version_newer("0.3.99","0.3.0"));assert(!remote_ota_version_newer("0.4.0evil","0.4.0"));assert(remote_ota_version_newer("1.0.0","0.4.0"));
 if(argc==2) {
  FILE *f=fopen(argv[1],"rb");assert(f);char input[4096];size_t n=fread(input,1,sizeof(input)-1,f);fclose(f);input[n]=0;
  j=cJSON_Parse(input);assert(j);cJSON *ota=cJSON_GetObjectItem(j,"ota");
  const cJSON *expiry=cJSON_GetObjectItem(ota,"expires_time_ms"),*target=cJSON_GetObjectItem(ota,"target_mac");
  assert(remote_ota_parse(ota,target->valuestring,"0.3.0",(int64_t)expiry->valuedouble-1000,&c));
  assert(remote_ota_canonical(&c,text,sizeof(text))>0);
  printf("CANONICAL_BEGIN\n%sCANONICAL_END\n",text);
  cJSON_Delete(j);
 }
 puts("PASS remote OTA MAC / version / time / expiry / maintenance / sequence / URL allowlist / duplicate fields");
}
