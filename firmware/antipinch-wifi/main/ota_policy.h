#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#define WEB_OTA_PREFIX 288
// 只接受同一產品的韌體，避免把轉譯器 mobileye_wifi.bin 燒進防夾模組
#define OTA_PROJECT_NAME "antipinch_wifi"
static inline uint32_t ota_le32(const uint8_t *p) {
 return (uint32_t)p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
// Reject releases without web OTA/health confirmation, including old 0.2.x builds.
static inline bool ota_supported_version(const char *v) {
 unsigned parts[3]={0};const char *p=v;
 for(int i=0;i<3;i++) {
  if(*p<'0'||*p>'9') return false;
  while(*p>='0'&&*p<='9') {if(parts[i]>999) return false;parts[i]=parts[i]*10+(*p++-'0');}
  if(i<2) {if(*p++!='.') return false;} else if(*p) return false;
 }
 return parts[0]>0||parts[1]>=3;
}
static inline const char *ota_validate_prefix(const uint8_t *p,size_t len,size_t total,size_t capacity,char version[32]) {
 if(total<WEB_OTA_PREFIX||total>capacity) return "Invalid firmware size";
 if(len<WEB_OTA_PREFIX) return "Incomplete firmware header";
 if(p[0]!=0xe9||p[1]<1||p[1]>16||p[12]!=9||p[13]!=0||p[23]!=1) return "Expected ESP32-S3 application image with SHA256";
 if(ota_le32(p+28)<256||ota_le32(p+32)!=0xabcd5432) return "Invalid application description";
 if(!memchr(p+80,0,32)||strcmp((const char*)p+80,OTA_PROJECT_NAME)) return "Wrong firmware project";
 if(!memchr(p+48,0,32)||!ota_supported_version((const char*)p+48)) return "Firmware must support OTA (version 0.3.0 or later)";
 memcpy(version,p+48,32);return NULL;
}
