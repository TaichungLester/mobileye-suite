#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef struct {unsigned failures;uint64_t window,locked_until;} admin_rate_t;
static inline bool admin_constant_equal(const void *a,const void *b,size_t n) {
 const uint8_t *x=a,*y=b;uint8_t v=0;for(size_t i=0;i<n;i++)v|=x[i]^y[i];return v==0;
}
static inline bool admin_password_valid(const char *p) {
 size_t n=strlen(p);if(n<10||n>64)return false;
 for(size_t i=0;i<n;i++)if((unsigned char)p[i]<32||(unsigned char)p[i]==127)return false;
 return true;
}
static inline void admin_rate_failure(admin_rate_t *r,uint64_t now) {
 if(!r->failures||now-r->window>=60000){r->window=now;r->failures=0;}
 if(++r->failures>=5){r->locked_until=now+60000;r->failures=0;}
}
static inline bool admin_rate_allowed(const admin_rate_t *r,uint64_t now) {return now>=r->locked_until;}
static inline const uint8_t *admin_ipv4(const uint8_t *p,size_t n) {
 static const uint8_t mapped[12]={0,0,0,0,0,0,0,0,0,0,255,255};
 if(n==4)return p;
 return n==16&&!memcmp(p,mapped,12)?p+12:NULL;
}
static inline bool admin_local_subnet(const uint8_t *local,size_t ln,const uint8_t *peer,size_t pn,const uint8_t ip[4],const uint8_t mask[4]) {
 const uint8_t *l=admin_ipv4(local,ln),*p=admin_ipv4(peer,pn);
 if(!l||!p||memcmp(l,ip,4)||!(ip[0]|ip[1]|ip[2]|ip[3])||!(mask[0]|mask[1]|mask[2]|mask[3])||p[0]==0||p[0]>=224)return false;
 for(int i=0;i<4;i++)if((p[i]&mask[i])!=(ip[i]&mask[i]))return false;
 return true;
}
static inline bool admin_host_matches(const char *host,const char *ip,const char *name) {
 char clean[80];size_t n=strlen(host);if(n==0||n>=sizeof(clean))return false;
 memcpy(clean,host,n+1);char *port=strchr(clean,':');
 if(port){if(strcmp(port,":80"))return false;*port=0;}
 for(char *p=clean;*p;p++)if(*p>='A'&&*p<='Z')*p+=32;
 if(!strcmp(clean,ip)||!strcmp(clean,name))return true;
 char full[80];size_t len=strlen(name);if(len+7>sizeof(full))return false;
 memcpy(full,name,len);memcpy(full+len,".local",7);return !strcmp(clean,full);
}
static inline bool admin_link_local6(const uint8_t *local,size_t ln,const uint8_t *peer,size_t pn,const uint8_t interface_ip[16]) {
 return ln==16&&pn==16&&local[0]==0xfe&&(local[1]&0xc0)==0x80&&
  peer[0]==0xfe&&(peer[1]&0xc0)==0x80&&!memcmp(local,interface_ip,16);
}
