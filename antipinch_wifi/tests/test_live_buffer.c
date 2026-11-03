#include "../main/live_buffer.h"
#include <assert.h>
#include <stdio.h>
typedef struct {unsigned calls[2],attempts;bool online,drop_link;} mock_t;
static bool allowed(void *ctx) {return ((mock_t*)ctx)->online;}
static bool send_once(unsigned site,const event_record_t *r,size_t n,void *ctx) {
 mock_t *m=ctx;(void)r;assert(n<=16);m->calls[site]++;m->attempts++;
 if(m->drop_link) m->online=false;
 return site==1; // Primary fails; secondary succeeds.
}
int main(void) {
 live_buffer_t b={0};event_record_t out[LIVE_CAPACITY],r={.boot_id=1,.id=1,.version=1,.code=EV_ANTIPINCH_FAULT};
 live_add(&b,&r,false,0);assert(b.count==0&&b.dropped[2]==1);
 live_add(&b,&r,true,0);r.version=2;live_add(&b,&r,true,0);assert(b.count==1);
 assert(live_take(&b,out)==1&&out[0].version==2);assert(live_take(&b,out)==0);
 live_add(&b,&r,true,0);live_sync(&b,1,true);assert(b.count==0);
 live_add(&b,&r,true,1);live_sync(&b,1,false);assert(b.count==0);
 live_buffer_t restart={0};assert(restart.count==0);
 for(unsigned i=0;i<LIVE_CAPACITY+1;i++) {r.id=i+1;live_add(&restart,&r,true,0);}
 assert(restart.count==LIVE_CAPACITY&&restart.dropped[2]==1);
 assert(live_take(&restart,out)==LIVE_CAPACITY);assert(live_take(&restart,out)==0);
 mock_t m={.online=true};live_dispatch(out,LIVE_CAPACITY,allowed,send_once,&m);
 assert(m.calls[0]==LIVE_CAPACITY/16&&m.calls[1]==LIVE_CAPACITY/16);assert(restart.count==0);
 live_dispatch(out,live_take(&restart,out),allowed,send_once,&m);assert(m.attempts==LIVE_CAPACITY/8);
 m=(mock_t){.online=true,.drop_link=true};live_dispatch(out,32,allowed,send_once,&m);assert(m.attempts==1);
 puts("PASS offline discard / latest event / consume once / link generation / capacity / reboot empty");
 puts("PASS HTTP primary failure still attempts secondary / no failed-batch retry / disconnect aborts remainder");
 live_buffer_t station[2]={0};r.id=1;r.version=1;
 live_add(&station[0],&r,true,0);live_add(&station[1],&r,true,0);
 size_t n=live_take(&station[0],out);m=(mock_t){.online=true};live_dispatch_site(0,out,n,allowed,send_once,&m);
 assert(m.calls[0]==1&&m.calls[1]==0&&station[1].count==1);
 r.version=2;live_add(&station[0],&r,true,0);live_add(&station[1],&r,true,0);
 r.id=2;r.code=EV_ANTIPINCH_FAULT;live_add(&station[0],&r,true,0);live_add(&station[1],&r,true,0);
 n=live_take(&station[1],out);assert(n==2&&out[0].version==2);
 m=(mock_t){.online=true};live_dispatch_site(1,out,n,allowed,send_once,&m);assert(m.calls[0]==0&&m.calls[1]==1);
 assert(station[0].count==2);live_sync(&station[0],1,true);live_sync(&station[1],1,true);
 assert(station[0].count==0&&station[1].count==0);
 puts("PASS independent station consume / fast-site failure preserves slow site / latest version and distinct events");
}
