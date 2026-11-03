#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

// Both inputs are network-order bytes. Accept IPv4 or IPv4-mapped IPv6 only.
static inline bool ap_address_matches(const uint8_t *address,size_t length,const uint8_t ap[4]) {
 if(length==4) return memcmp(address,ap,4)==0;
 if(length!=16) return false;
 static const uint8_t mapped_prefix[12]={0,0,0,0,0,0,0,0,0,0,255,255};
 return memcmp(address,mapped_prefix,12)==0 && memcmp(address+12,ap,4)==0;
}
