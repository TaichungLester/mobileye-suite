#include "clock_service.h"
#include <time.h>
#include <sys/time.h>
#include <stdatomic.h>
#include "driver/i2c_master.h"
#include "esp_timer.h"
#include "esp_sntp.h"
#include "nvs.h"
static i2c_master_dev_handle_t rtc;
static uint64_t age_base,last_checkpoint;
static int64_t saved_wall;
static bool sntp_started,wall_adjusted;
static atomic_bool network_synced;
static void time_synced(struct timeval *tv) {(void)tv;atomic_store(&network_synced,true);}
bool clock_network_synced(void) {return atomic_load(&network_synced);}
uint64_t clock_mono_ms(void) {return esp_timer_get_time()/1000;}
int64_t clock_epoch_ms(void) {struct timeval t;gettimeofday(&t,NULL);return t.tv_sec>=1704067200LL?(int64_t)t.tv_sec*1000+t.tv_usec/1000:0;}
static int bcd(uint8_t v) {return (v>>4)*10+(v&15);}
static uint8_t to_bcd(int v) {return ((v/10)<<4)|(v%10);}
esp_err_t clock_init(void) {
 nvs_handle_t n;if(nvs_open("adas_clock",NVS_READONLY,&n)==ESP_OK) {nvs_get_u64(n,"age",&age_base);nvs_get_i64(n,"wall",&saved_wall);nvs_close(n);}
 i2c_master_bus_handle_t bus;
 i2c_master_bus_config_t b={.i2c_port=I2C_NUM_0,.sda_io_num=GPIO_NUM_39,.scl_io_num=GPIO_NUM_38,.clk_source=I2C_CLK_SRC_DEFAULT,.glitch_ignore_cnt=7,.flags.enable_internal_pullup=true};
 if(i2c_new_master_bus(&b,&bus)==ESP_OK) {
  i2c_device_config_t d={.dev_addr_length=I2C_ADDR_BIT_LEN_7,.device_address=0x51,.scl_speed_hz=100000};
  if(i2c_master_bus_add_device(bus,&d,&rtc)==ESP_OK) {
   uint8_t reg=4,v[7];
   if(i2c_master_transmit_receive(rtc,&reg,1,v,sizeof(v),100)==ESP_OK && !(v[0]&0x80)) {
    struct tm t={.tm_sec=bcd(v[0]&0x7f),.tm_min=bcd(v[1]&0x7f),.tm_hour=bcd(v[2]&0x3f),.tm_mday=bcd(v[3]&0x3f),.tm_mon=bcd(v[5]&0x1f)-1,.tm_year=100+bcd(v[6])};
    if(t.tm_year>=124&&t.tm_year<=199&&t.tm_mon>=0&&t.tm_mon<=11&&t.tm_mday>=1&&t.tm_mday<=31&&t.tm_hour<24&&t.tm_min<60&&t.tm_sec<60) {
     struct timeval tv={.tv_sec=mktime(&t)};settimeofday(&tv,NULL);
    }
   }
  }
 }
 return ESP_OK;
}
void clock_start_sntp(void) {if(sntp_started) return;sntp_started=true;esp_sntp_set_time_sync_notification_cb(time_synced);esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);esp_sntp_setservername(0,"pool.ntp.org");esp_sntp_setservername(1,"time.google.com");esp_sntp_init();}
uint64_t clock_age_ms(void) {return age_base+clock_mono_ms();}
void clock_age_floor(uint64_t v) {if(clock_age_ms()<v) age_base=v;}
void clock_checkpoint(void) {
 uint64_t mono=clock_mono_ms(); if(mono-last_checkpoint<60000) return;last_checkpoint=mono;
 int64_t epoch=clock_epoch_ms();
 // Restore elapsed powered-off time once wall clock becomes available.
 if(!wall_adjusted && epoch>0) {if(saved_wall>0&&epoch>saved_wall) {uint64_t gap=epoch-saved_wall;if(gap>mono) age_base+=gap-mono;}wall_adjusted=true;}
 nvs_handle_t n;if(nvs_open("adas_clock",NVS_READWRITE,&n)==ESP_OK) {nvs_set_u64(n,"age",clock_age_ms());nvs_set_i64(n,"wall",epoch);nvs_commit(n);nvs_close(n);}
 if(rtc&&epoch>0) {
  time_t s=epoch/1000;struct tm t;gmtime_r(&s,&t);
  uint8_t data[]={4,to_bcd(t.tm_sec),to_bcd(t.tm_min),to_bcd(t.tm_hour),to_bcd(t.tm_mday),to_bcd(t.tm_wday),to_bcd(t.tm_mon+1),to_bcd(t.tm_year-100)};
  i2c_master_transmit(rtc,data,sizeof(data),100);
 }
}
