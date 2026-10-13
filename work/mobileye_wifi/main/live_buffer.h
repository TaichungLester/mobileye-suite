#pragma once
#include "event_engine.h"
#include <string.h>
#define LIVE_CAPACITY 1024
#define LIVE_BATCH_MAX 16
typedef struct {
 event_record_t records[LIVE_CAPACITY];
 size_t count;
 uint32_t generation,dropped[3];
} live_buffer_t;
static inline void live_drop(live_buffer_t *b,const event_record_t *r) {
 b->dropped[r->code==EV_HEARTBEAT?0:r->code==EV_STATE?1:2]++;
}
static inline void live_clear(live_buffer_t *b) {
 for(size_t i=0;i<b->count;i++) live_drop(b,&b->records[i]);
 b->count=0;
}
static inline void live_sync(live_buffer_t *b,uint32_t generation,bool online) {
 if(b->generation!=generation || !online) live_clear(b);
 b->generation=generation;
}
static inline void live_add(live_buffer_t *b,const event_record_t *r,bool online,uint32_t generation) {
 live_sync(b,generation,online);
 if(!online) {live_drop(b,r);return;}
 for(size_t i=0;i<b->count;i++) if(b->records[i].boot_id==r->boot_id && b->records[i].id==r->id) {
  if(r->version>b->records[i].version) b->records[i]=*r;
  return;
 }
 if(b->count==LIVE_CAPACITY) {live_drop(b,r);return;}
 b->records[b->count++]=*r;
}
// Consume before HTTP; failure must never return a record to the buffer.
static inline size_t live_take(live_buffer_t *b,event_record_t *out) {
 size_t n=b->count;memcpy(out,b->records,n*sizeof(*out));b->count=0;return n;
}
typedef bool (*live_allowed_fn)(void *ctx);
typedef bool (*live_send_fn)(unsigned site,const event_record_t *r,size_t n,void *ctx);
static inline void live_dispatch_site(unsigned site,const event_record_t *r,size_t count,
 live_allowed_fn allowed,live_send_fn send,void *ctx) {
 for(size_t offset=0;offset<count;offset+=LIVE_BATCH_MAX) {
  size_t n=count-offset;if(n>LIVE_BATCH_MAX) n=LIVE_BATCH_MAX;
  if(!allowed(ctx)) return;
  (void)send(site,r+offset,n,ctx);
 }
}
static inline void live_dispatch(const event_record_t *r,size_t count,
 live_allowed_fn allowed,live_send_fn send,void *ctx) {
 for(size_t offset=0;offset<count;offset+=LIVE_BATCH_MAX) {
  size_t n=count-offset;if(n>LIVE_BATCH_MAX) n=LIVE_BATCH_MAX;
  for(unsigned site=0;site<2;site++) {
   if(!allowed(ctx)) return;
   (void)send(site,r+offset,n,ctx); // Deliberately ignore failure: never retry.
  }
 }
}
