#include "../main/ap_access.h"
#include <assert.h>
#include <stdio.h>
int main(void) {
 const uint8_t ap[4]={192,168,4,1},lan[4]={192,168,218,20};
 uint8_t mapped[16]={0,0,0,0,0,0,0,0,0,0,255,255,192,168,4,1};
 assert(ap_address_matches(ap,4,ap));
 assert(!ap_address_matches(lan,4,ap));
 assert(ap_address_matches(mapped,16,ap));
 mapped[15]=2;assert(!ap_address_matches(mapped,16,ap));
 mapped[15]=1;mapped[0]=32;assert(!ap_address_matches(mapped,16,ap));
 assert(!ap_address_matches(ap,3,ap));
 puts("PASS AP IPv4 / mapped IPv6 accepted; LAN / native IPv6 / malformed denied");
 return 0;
}
