#include "record_store.h"
#include "clock_service.h"
#include <stddef.h>
#include <stdlib.h>
#include <string.h>
#include "esp_partition.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"
#define MAGIC 0xAD450102u
#define LEGACY_MAGIC 0xAD450101u
_Static_assert(offsetof(event_record_t,vehicle_no)==104,"Legacy event prefix must remain compatible");
#define SLOT_SIZE 256u
#define SECTOR_SIZE 4096u
#define PER_SECTOR 16u
#define LIVE 4u
#define TTL_MS (72ULL*3600*1000)
typedef struct {
 uint32_t magic, crc;
 uint64_t sequence, age_ms;
 int64_t written_epoch;
 uint8_t flags, reserved[7];
 event_record_t record;
 uint8_t pad[SLOT_SIZE-40-sizeof(event_record_t)];
} disk_record_t;
_Static_assert(sizeof(disk_record_t)==256,"Flash record must be exactly 256 bytes");
typedef struct { uint64_t sequence,boot,age; int64_t epoch; uint32_t id,version; uint8_t flags,code,closed,occupied; } index_t;
static const esp_partition_t *partition;
static SemaphoreHandle_t lock;
static index_t *index_data;
static uint32_t capacity,head;
static uint64_t next_seq;
static store_stats_t stats;
static uint32_t crc32(const void *p,size_t len) { uint32_t c=~0u; const uint8_t *b=p; while(len--) {c^=*b++;for(int i=0;i<8;i++) c=(c>>1)^((c&1)?0xedb88320u:0);}return ~c; }
static bool live(const index_t *i) {return i->occupied && (i->flags&LIVE);}
static bool pending(const index_t *i) {return live(i) && (i->flags&3);}
static bool expired(const index_t *i) {
 int64_t now=clock_epoch_ms(); uint64_t age=clock_age_ms();
 if(i->epoch>0 && now>=i->epoch) return (uint64_t)(now-i->epoch)>TTL_MS;
 return age>=i->age && age-i->age>TTL_MS;
}
static void account_drop(const index_t *i) { if(pending(i)) stats.dropped[i->code==EV_HEARTBEAT?0:i->code==EV_STATE?1:2]++; }
static esp_err_t set_flags(uint32_t slot,uint8_t flags) {
 esp_err_t err=esp_partition_write(partition,slot*SLOT_SIZE+offsetof(disk_record_t,flags),&flags,1);
 if(err==ESP_OK) index_data[slot].flags=flags; else stats.write_errors++;
 return err;
}
// The CRC excludes the mutable ACK/live byte; immutable data is committed before magic.
static uint32_t record_crc(const disk_record_t *d) { return crc32(&d->sequence,24)^crc32(&d->record,sizeof(d->record)); }
static bool disk_valid(const disk_record_t *d) {
 if(d->magic==MAGIC) return d->crc==record_crc(d) && memchr(d->record.vehicle_no,0,VEHICLE_NO_LEN)!=NULL;
 return d->magic==LEGACY_MAGIC && d->crc==(crc32(&d->sequence,24)^crc32(&d->record,104));
}
static event_record_t disk_event(const disk_record_t *d) {
 event_record_t r=d->record;
 if(d->magic==LEGACY_MAGIC) memset(r.vehicle_no,0,sizeof(r.vehicle_no));
 return r;
}
static void index_record(uint32_t slot,const disk_record_t *d) {
 index_data[slot]=(index_t){.sequence=d->sequence,.boot=d->record.boot_id,.age=d->age_ms,.epoch=d->written_epoch,
 .id=d->record.id,.version=d->record.version,.flags=d->flags,.code=d->record.code,.closed=d->record.closed,.occupied=1};
}
static void counters_save(void) {
 nvs_handle_t n; if(nvs_open("adas_store",NVS_READWRITE,&n)==ESP_OK) { nvs_set_blob(n,"drops",stats.dropped,sizeof(stats.dropped)); nvs_commit(n); nvs_close(n); }
}
static int find_latest(uint64_t boot,uint32_t id) {
 int best=-1; for(uint32_t i=0;i<capacity;i++) if(live(&index_data[i])&&index_data[i].boot==boot&&index_data[i].id==id &&
 (best<0||index_data[i].sequence>index_data[best].sequence)) best=(int)i;
 return best;
}
esp_err_t store_init(void) {
 lock=xSemaphoreCreateMutex(); if(!lock) return ESP_ERR_NO_MEM;
 partition=esp_partition_find_first(ESP_PARTITION_TYPE_DATA,0x40,"records"); if(!partition) return ESP_ERR_NOT_FOUND;
 capacity=partition->size/SLOT_SIZE;
 index_data=heap_caps_calloc(capacity,sizeof(index_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!index_data) return ESP_ERR_NO_MEM;
 nvs_handle_t n; if(nvs_open("adas_store",NVS_READONLY,&n)==ESP_OK) {size_t len=sizeof(stats.dropped);nvs_get_blob(n,"drops",stats.dropped,&len);nvs_close(n);}
 disk_record_t d;
 for(uint32_t i=0;i<capacity;i++) {
  esp_err_t err=esp_partition_read(partition,i*SLOT_SIZE,&d,sizeof(d)); if(err!=ESP_OK) return err;
  bool erased=true; const uint8_t *bytes=(const uint8_t*)&d; for(size_t j=0;j<sizeof(d);j++) if(bytes[j]!=255) {erased=false;break;}
  if(erased) continue;
  index_data[i].occupied=1;
  if(!disk_valid(&d)||!d.sequence) {stats.corrupt++;continue;}
  index_record(i,&d);
  if(d.sequence>next_seq) {next_seq=d.sequence;head=(i+1)%capacity;}
  clock_age_floor(d.age_ms);
 }
 // Recover a power cut between committing a new version and obsoleting the old one.
 // Sorting metadata avoids quadratic recovery over 32768 slots.
 typedef struct {uint64_t boot,seq;uint32_t id,slot;} key_t;
 key_t *keys=heap_caps_malloc(capacity*sizeof(key_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!keys) return ESP_ERR_NO_MEM;
 size_t count=0; for(uint32_t i=0;i<capacity;i++) if(live(&index_data[i])) keys[count++]=(key_t){index_data[i].boot,index_data[i].sequence,index_data[i].id,i};
 // Local insertion into a hash table identifies the latest committed version per ID.
 uint32_t hash_size=1; while(hash_size<capacity*2) hash_size*=2;
 uint32_t *hash=heap_caps_calloc(hash_size,sizeof(uint32_t),MALLOC_CAP_SPIRAM|MALLOC_CAP_8BIT);
 if(!hash) {free(keys);return ESP_ERR_NO_MEM;}
 for(size_t k=0;k<count;k++) {
  uint32_t h=(uint32_t)(keys[k].boot^(keys[k].boot>>32)^keys[k].id*2654435761u)&(hash_size-1);
  while(hash[h]) { key_t *old=&keys[hash[h]-1]; if(old->boot==keys[k].boot&&old->id==keys[k].id) break; h=(h+1)&(hash_size-1); }
  if(!hash[h]) hash[h]=k+1;
  else {key_t *old=&keys[hash[h]-1]; if(old->seq<keys[k].seq) {set_flags(old->slot,index_data[old->slot].flags&~LIVE);hash[h]=k+1;}
   else set_flags(keys[k].slot,index_data[keys[k].slot].flags&~LIVE);}
 }
 free(hash);free(keys);
 // Previously ongoing events have no reliable cross-reboot continuity; finalize explicitly.
 for(uint32_t i=0;i<capacity;i++) if(live(&index_data[i])&&!index_data[i].closed) {
  if(esp_partition_read(partition,i*SLOT_SIZE,&d,sizeof(d))==ESP_OK) {event_record_t r=disk_event(&d);r.closed=1;r.reason=END_REBOOT;r.version++; esp_err_t err=store_put(&r);if(err!=ESP_OK) return err;}
 }
 ESP_LOGI("store","8MiB journal: %lu slots; corrupt/torn=%lu",(unsigned long)capacity,(unsigned long)stats.corrupt);
 return ESP_OK;
}
static esp_err_t allocate(uint32_t *out,int preserve) {
 // Prefer erased slots; no repeated erase/write of the same current-event sector.
 for(uint32_t j=0;j<capacity;j++) {uint32_t i=(head+j)%capacity;if(!index_data[i].occupied) {*out=i;return ESP_OK;}}
 int chosen=-1,best_rank=100; uint64_t oldest=UINT64_MAX;
 for(uint32_t base=0;base<capacity;base+=PER_SECTOR) {
  if(preserve>=0 && (uint32_t)preserve>=base && (uint32_t)preserve<base+PER_SECTOR) continue;
  int rank=0; bool protected=false; uint64_t first=UINT64_MAX;
  for(uint32_t j=base;j<base+PER_SECTOR;j++) {
   index_t *i=&index_data[j]; if(i->sequence && i->sequence<first) first=i->sequence;
   if(!live(i)) continue;
   if(!i->closed) {protected=true;break;}
   if(pending(i)&&!expired(i)) {int r=i->code==EV_HEARTBEAT?1:i->code==EV_STATE?2:3;if(r>rank) rank=r;}
  }
  if(!protected && (rank<best_rank||(rank==best_rank&&first<oldest))) {chosen=base;best_rank=rank;oldest=first;}
 }
 if(chosen<0) return ESP_ERR_NO_MEM;
 esp_err_t err=esp_partition_erase_range(partition,chosen*SLOT_SIZE,SECTOR_SIZE);
 if(err!=ESP_OK) {stats.write_errors++;return err;}
 for(uint32_t i=chosen;i<chosen+PER_SECTOR;i++) {account_drop(&index_data[i]);memset(&index_data[i],0,sizeof(index_t));}
 counters_save();
 *out=chosen; return ESP_OK;
}
esp_err_t store_put(const event_record_t *r) {
 xSemaphoreTake(lock,portMAX_DELAY);
 int old=find_latest(r->boot_id,r->id);
 if(old>=0 && index_data[old].version>=r->version) {xSemaphoreGive(lock);return ESP_OK;}
 uint32_t slot; esp_err_t err=allocate(&slot,old);
 if(err==ESP_OK) {
  disk_record_t d; memset(&d,255,sizeof(d)); d.sequence=++next_seq; d.age_ms=clock_age_ms();d.written_epoch=clock_epoch_ms();d.record=*r;d.crc=record_crc(&d);
  // Mark RAM occupied even on a torn write; never program a non-erased slot again.
  index_data[slot].occupied=1;
  err=esp_partition_write(partition,slot*SLOT_SIZE,&d,sizeof(d));
  if(err==ESP_OK) {uint32_t magic=MAGIC;err=esp_partition_write(partition,slot*SLOT_SIZE,&magic,sizeof(magic));}
  if(err==ESP_OK) {d.magic=MAGIC;index_record(slot,&d);head=(slot+1)%capacity;
   if(old>=0) err=set_flags(old,index_data[old].flags&~LIVE);
  } else stats.write_errors++;
 }
 xSemaphoreGive(lock);return err;
}
void store_expire(void) {
 xSemaphoreTake(lock,portMAX_DELAY);bool changed=false;
 for(uint32_t i=0;i<capacity;i++) if(live(&index_data[i])&&index_data[i].closed&&expired(&index_data[i])) {
  index_t snapshot=index_data[i]; if(set_flags(i,index_data[i].flags&~LIVE)==ESP_OK) {account_drop(&snapshot);changed=true;}
 }
 if(changed) counters_save();
 xSemaphoreGive(lock);
}
uint64_t store_highwater(void) {xSemaphoreTake(lock,portMAX_DELAY);uint64_t n=next_seq;xSemaphoreGive(lock);return n;}
size_t store_batch(unsigned endpoint,store_item_t *items,size_t max,uint64_t limit) {
 if(endpoint>1||max>STORE_BATCH_MAX) return 0;
 xSemaphoreTake(lock,portMAX_DELAY); size_t count=0;
 // Select oldest pending sequence, irrespective of physical journal wrap.
 for(uint32_t i=0;i<capacity;i++) {
  index_t *m=&index_data[i];if(!live(m)||!(m->flags&(1u<<endpoint))||m->sequence>limit) continue;
  size_t pos=0;while(pos<count&&items[pos].sequence<m->sequence) pos++;
  if(pos>=max) continue;
  if(count<max) count++;
  memmove(&items[pos+1],&items[pos],(count-pos-1)*sizeof(*items));
  items[pos].slot=i;items[pos].sequence=m->sequence;
 }
 for(size_t j=0;j<count;j++) {
  disk_record_t d;esp_err_t err=esp_partition_read(partition,items[j].slot*SLOT_SIZE,&d,sizeof(d));
  if(err!=ESP_OK) {stats.write_errors++;count=j;break;}
  if(!disk_valid(&d)) {
   stats.corrupt++;
   index_t bad=index_data[items[j].slot];
   if(set_flags(items[j].slot,bad.flags&~LIVE)==ESP_OK) {account_drop(&bad);counters_save();}
   count=j;break;
  }
  items[j].record=disk_event(&d);
 }
 xSemaphoreGive(lock);return count;
}
esp_err_t store_ack(unsigned endpoint,const store_item_t *items,size_t count) {
 if(endpoint>1) return ESP_ERR_INVALID_ARG;
 xSemaphoreTake(lock,portMAX_DELAY);esp_err_t result=ESP_OK;
 for(size_t j=0;j<count;j++) {
  uint32_t slot=items[j].slot;if(slot>=capacity) continue;
  // Old HTTP response cannot ACK a newer version or a reused sector.
  if(index_data[slot].sequence!=items[j].sequence||!live(&index_data[slot])) continue;
  esp_err_t err=set_flags(slot,index_data[slot].flags&~(1u<<endpoint));if(err!=ESP_OK) result=err;
 }
 xSemaphoreGive(lock);return result;
}
store_stats_t store_stats(void) {
 xSemaphoreTake(lock,portMAX_DELAY);store_stats_t s=stats;s.capacity=capacity;s.used=0;s.pending[0]=s.pending[1]=0;
 for(uint32_t i=0;i<capacity;i++) if(live(&index_data[i])) {s.used++;for(int e=0;e<2;e++) if(index_data[i].flags&(1u<<e)) s.pending[e]++;}
 xSemaphoreGive(lock);return s;
}
