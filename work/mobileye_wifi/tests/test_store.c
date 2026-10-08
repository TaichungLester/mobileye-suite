// Compile the real journal against a NOR flash model: bits can only go 1 -> 0.
#include <assert.h>
#include <stdio.h>
#include "../main/record_store.c"
static uint8_t flash[16384],drops[12];
static uint64_t fake_age;
static int64_t fake_epoch;
static int fail_after=-1;
static const esp_partition_t part={sizeof(flash)};
const esp_partition_t *esp_partition_find_first(int t,int s,const char *n) {(void)t;(void)s;(void)n;return &part;}
esp_err_t esp_partition_read(const esp_partition_t *p,size_t off,void *dst,size_t len) {assert(off+len<=p->size);memcpy(dst,flash+off,len);return ESP_OK;}
esp_err_t esp_partition_write(const esp_partition_t *p,size_t off,const void *src,size_t len) {
 assert(off+len<=p->size);
 if(fail_after==0) {fail_after=-1;return ESP_FAIL;}if(fail_after>0) fail_after--;
 const uint8_t *b=src;for(size_t i=0;i<len;i++) {assert((flash[off+i]&b[i])==b[i]);flash[off+i]&=b[i];}return ESP_OK;
}
esp_err_t esp_partition_erase_range(const esp_partition_t *p,size_t off,size_t len) {assert(off%4096==0&&len%4096==0&&off+len<=p->size);memset(flash+off,255,len);return ESP_OK;}
esp_err_t nvs_open(const char *name,int mode,nvs_handle_t *n) {(void)name;(void)mode;*n=1;return ESP_OK;}
esp_err_t nvs_get_blob(nvs_handle_t n,const char *key,void *dst,size_t *len) {(void)n;(void)key;assert(*len==12);memcpy(dst,drops,12);return ESP_OK;}
esp_err_t nvs_set_blob(nvs_handle_t n,const char *key,const void *src,size_t len) {(void)n;(void)key;assert(len==12);memcpy(drops,src,12);return ESP_OK;}
esp_err_t nvs_commit(nvs_handle_t n) {(void)n;return ESP_OK;}
void nvs_close(nvs_handle_t n) {(void)n;}
int64_t clock_epoch_ms(void) {return fake_epoch;}
uint64_t clock_age_ms(void) {return fake_age;}
void clock_age_floor(uint64_t v) {if(fake_age<v) fake_age=v;}
static void reboot(void) {free(index_data);index_data=NULL;memset(&stats,0,sizeof(stats));head=0;next_seq=0;assert(store_init()==ESP_OK);}
static void reset(void) {memset(flash,255,sizeof(flash));memset(drops,0,12);fake_epoch=0;fake_age=100;fail_after=-1;reboot();}
static event_record_t record(uint32_t id,int code,bool closed) {event_record_t r={0};r.boot_id=42;r.id=id;r.code=(uint8_t)code;r.closed=closed;r.version=1;return r;}
int main(void) {
 store_item_t batch[16],old[16];size_t n;
 reset();disk_record_t legacy;memset(&legacy,255,sizeof(legacy));
 legacy.magic=LEGACY_MAGIC;legacy.sequence=1;legacy.age_ms=fake_age;legacy.written_epoch=0;
 event_record_t legacy_r=record(99,EV_FCW,true);memcpy(&legacy.record,&legacy_r,104);
 legacy.crc=crc32(&legacy.sequence,24)^crc32(&legacy.record,104);memcpy(flash,&legacy,sizeof(legacy));
 reboot();assert(stats.corrupt==0);assert(store_batch(0,batch,16,store_highwater())==1);assert(batch[0].record.vehicle_no[0]==0);
 event_record_t named=record(100,EV_FCW,true);strcpy(named.vehicle_no,"ABC-1234");assert(store_put(&named)==ESP_OK);reboot();
 assert(store_batch(0,batch,16,store_highwater())==2);assert(!strcmp(batch[1].record.vehicle_no,"ABC-1234"));
 puts("PASS legacy journal and vehicle number survive reboot");
 reset();event_record_t r=record(1,EV_FCW,true);assert(store_put(&r)==ESP_OK);
 n=store_batch(0,batch,16,store_highwater());assert(n==1);assert(store_ack(0,batch,n)==ESP_OK);
 assert(store_batch(0,batch,16,store_highwater())==0);assert(store_batch(1,batch,16,store_highwater())==1);
 reboot();assert(store_stats().pending[0]==0&&store_stats().pending[1]==1);
 puts("PASS independent endpoint ACKs survive reboot");

 reset();r=record(1,EV_FCW,true);assert(store_put(&r)==ESP_OK);
 assert(store_batch(0,old,16,store_highwater())==1);
 r.version=2;assert(store_put(&r)==ESP_OK);assert(store_ack(0,old,1)==ESP_OK);
 n=store_batch(0,batch,16,store_highwater());assert(n==1&&batch[0].record.version==2);
 puts("PASS old HTTP response cannot ACK a newer version");

 reset();r=record(1,EV_FCW,true);assert(store_put(&r)==ESP_OK);r.version=2;
 fail_after=1;assert(store_put(&r)!=ESP_OK);reboot();
 n=store_batch(0,batch,16,store_highwater());assert(n==1&&batch[0].record.version==1);
 assert(store_put(&r)==ESP_OK);reboot();assert(store_stats().used==1);
 puts("PASS power cut before magic preserves previous committed record");

 reset();r=record(1,EV_FCW,true);assert(store_put(&r)==ESP_OK);r.version=2;
 fail_after=2;assert(store_put(&r)!=ESP_OK);reboot();
 n=store_batch(0,batch,16,store_highwater());assert(n==1&&batch[0].record.version==2);
 puts("PASS recovery deduplicates power cut before obsolete flag");

 reset();r=record(1,EV_PDZ_FRONT,false);assert(store_put(&r)==ESP_OK);reboot();
 n=store_batch(0,batch,16,store_highwater());assert(n==1&&batch[0].record.closed&&batch[0].record.reason==END_REBOOT);
 puts("PASS reboot finalizes ongoing event explicitly");

 reset();for(unsigned i=1;i<=64;i++) {r=record(i,i<=16?EV_HEARTBEAT:EV_FCW,true);assert(store_put(&r)==ESP_OK);}
 r=record(65,EV_FCW,true);assert(store_put(&r)==ESP_OK);assert(store_stats().dropped[0]==16&&store_stats().dropped[2]==0);
 reboot();assert(store_stats().dropped[0]==16);
 puts("PASS full journal evicts heartbeat sector before events / persisted counters");

 reset();for(unsigned i=1;i<=64;i++) {r=record(i,EV_FCW,true);assert(store_put(&r)==ESP_OK);}
 r=record(1,EV_FCW,true);r.version=2;assert(store_put(&r)==ESP_OK);
 int latest=find_latest(42,1);assert(latest>=0&&index_data[latest].version==2&&live(&index_data[latest]));
 reboot();latest=find_latest(42,1);assert(latest>=0&&index_data[latest].version==2);
 puts("PASS full-journal version update preserves old sector until new commit");

 reset();r=record(1,EV_FCW,true);assert(store_put(&r)==ESP_OK);fake_age+=72ULL*3600*1000+1;store_expire();
 assert(store_stats().used==0&&store_stats().dropped[2]==1);
 puts("PASS 72-hour expiry and drop accounting");

 reset();r=record(1,EV_FCW,true);assert(store_put(&r)==ESP_OK);
 flash[40]^=1;assert(store_batch(0,batch,16,store_highwater())==0);assert(store_stats().used==0);
 r=record(2,EV_FCW,true);assert(store_put(&r)==ESP_OK);assert(store_batch(0,batch,16,store_highwater())==1);
 puts("PASS corrupt record does not permanently block upload queue");
 puts("ALL JOURNAL TESTS PASSED");free(index_data);return 0;
}
