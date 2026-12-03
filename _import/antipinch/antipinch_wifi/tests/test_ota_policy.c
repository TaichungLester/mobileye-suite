#include "../main/ota_policy.h"
#include <assert.h>
#include <stdio.h>
static void put32(uint8_t *p,uint32_t n) {for(int i=0;i<4;i++)p[i]=(uint8_t)(n>>(i*8));}
int main(int argc,char **argv) {
 uint8_t p[WEB_OTA_PREFIX]={0};char version[32];
 p[0]=0xe9;p[1]=3;p[12]=9;p[23]=1;put32(p+28,256);put32(p+32,0xabcd5432);
 strcpy((char*)p+48,"0.3.0");strcpy((char*)p+80,"antipinch_wifi");
 assert(!ota_validate_prefix(p,sizeof(p),1000000,0x300000,version));assert(!strcmp(version,"0.3.0"));
 assert(ota_validate_prefix(p,100,1000000,0x300000,version));
 assert(ota_validate_prefix(p,sizeof(p),287,0x300000,version));
 assert(ota_validate_prefix(p,sizeof(p),0x300001,0x300000,version));
 p[12]=0;assert(ota_validate_prefix(p,sizeof(p),1000000,0x300000,version));p[12]=9;
 p[23]=0;assert(ota_validate_prefix(p,sizeof(p),1000000,0x300000,version));p[23]=1;
 p[0]=0;assert(ota_validate_prefix(p,sizeof(p),1000000,0x300000,version));p[0]=0xe9;
 strcpy((char*)p+80,"hello_world");assert(ota_validate_prefix(p,sizeof(p),1000000,0x300000,version));strcpy((char*)p+80,"antipinch_wifi");
 memset(p+48,'x',32);assert(ota_validate_prefix(p,sizeof(p),1000000,0x300000,version));strcpy((char*)p+48,"0.2.4");
 assert(ota_validate_prefix(p,sizeof(p),1000000,0x300000,version));
 assert(!ota_supported_version("0.2.99"));assert(!ota_supported_version("0.3.0bad"));assert(!ota_supported_version("-1.3.0"));assert(!ota_supported_version("0.3"));
 assert(ota_supported_version("0.3.1"));assert(ota_supported_version("1.0.0"));
 if(argc==2) {
  FILE *f=fopen(argv[1],"rb");assert(f);fseek(f,0,SEEK_END);long size=ftell(f);rewind(f);
  assert(fread(p,1,sizeof(p),f)==sizeof(p));fclose(f);
  const char *error=ota_validate_prefix(p,sizeof(p),(size_t)size,0x300000,version);
  if(error) {puts(error);return 1;}printf("PASS actual build image header: version=%s bytes=%ld\n",version,size);
 }
 puts("PASS web OTA size / split header / chip / project / SHA256 required / supported version");
}
