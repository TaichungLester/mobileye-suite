#include "../main/admin_policy.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 assert(admin_password_valid("admin123456"));assert(!admin_password_valid("0000"));assert(!admin_password_valid("abcdefghij\n"));
 char huge[66];memset(huge,'a',65);huge[65]=0;assert(!admin_password_valid(huge));
 assert(admin_constant_equal("abc","abc",3));assert(!admin_constant_equal("abc","abd",3));
 uint8_t ip[]={192,168,1,20},mask[]={255,255,255,0},peer[]={192,168,1,40},other[]={192,168,2,40},zero[]={0,0,0,0};
 assert(admin_local_subnet(ip,4,peer,4,ip,mask));assert(!admin_local_subnet(ip,4,other,4,ip,mask));
 assert(!admin_local_subnet(other,4,peer,4,ip,mask));assert(!admin_local_subnet(ip,4,peer,4,ip,zero));
 uint8_t mapped[]={0,0,0,0,0,0,0,0,0,0,255,255,192,168,1,40};
 assert(admin_local_subnet(ip,4,mapped,16,ip,mask));mapped[0]=1;assert(!admin_local_subnet(ip,4,mapped,16,ip,mask));
 assert(admin_host_matches("192.168.1.20","192.168.1.20","adas-568aec"));assert(admin_host_matches("192.168.1.20:80","192.168.1.20","adas-568aec"));
 assert(admin_host_matches("ADAS-568AEC.local","192.168.1.20","adas-568aec"));assert(admin_host_matches("adas-568aec","192.168.1.20","adas-568aec"));
 assert(!admin_host_matches("evil.example","192.168.1.20","adas-568aec"));assert(!admin_host_matches("adas-568aec.local.evil","192.168.1.20","adas-568aec"));
 assert(!admin_host_matches("192.168.1.20:8080","192.168.1.20","adas-568aec"));
 uint8_t ll[16]={0xfe,0x80,0,0,0,0,0,0,0,0,0,0,0,0,0,1},ll_peer[16]={0xfe,0x80,0,0,0,0,0,0,0,0,0,0,0,0,0,2};
 assert(admin_link_local6(ll,16,ll_peer,16,ll));ll_peer[0]=0x20;assert(!admin_link_local6(ll,16,ll_peer,16,ll));
 admin_rate_t r={0};for(int i=0;i<4;i++)admin_rate_failure(&r,1000+i);
 assert(admin_rate_allowed(&r,1004));admin_rate_failure(&r,1004);assert(!admin_rate_allowed(&r,61003));assert(admin_rate_allowed(&r,61004));
 puts("PASS management subnet / IPv4-mapped IPv6 / Host rebinding guard / password policy / rate limit");
}
