#include "event_engine.h"
#include <string.h>
#include "config.h"
#include "record_store.h"
#include "clock_service.h"
#include "network.h"
#include "cloud.h"
#include "status_led.h"
#include "web_ota.h"
#include "remote_ota.h"
#include "gyro_diag.h"
#include "driving_settings.h"
#include "driver/twai.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static event_engine_t engine;
static driving_engine_t driving;
static void driving_event(uint8_t code,uint64_t start,int64_t epoch,void *context) {
 (void)context;uint64_t now=clock_mono_ms();
 event_record_t r=engine_state(&engine,code,now,clock_epoch_ms());
 r.start_ms=start;r.start_epoch_ms=epoch;r.time_valid=epoch>0;r.closed=1;r.reason=END_CLEARED;
 r.source=code==EV_HARSH_TURN?0x703:0x760;
 cloud_enqueue(&r,NULL);
 ESP_LOGI("driving","%s start_uptime=%llu",event_code_name(code),(unsigned long long)start);
}
void app_main(void) {
 esp_err_t err=nvs_flash_init();
 // Do not silently erase credentials or settings if NVS is incompatible/full.
 ESP_ERROR_CHECK(err);ESP_ERROR_CHECK(status_led_init());ESP_ERROR_CHECK(config_init());ESP_ERROR_CHECK(clock_init());
 ESP_ERROR_CHECK(driving_settings_init());
 ESP_ERROR_CHECK(network_init());ESP_ERROR_CHECK(remote_ota_init());ESP_ERROR_CHECK(cloud_init());
 esp_err_t gyro_error=gyro_diag_init();
 if(gyro_error!=ESP_OK)ESP_LOGW("mobileye","GYRO diagnostics disabled: %s; normal operation continues",esp_err_to_name(gyro_error));
 app_config_t c=config_get();engine_config_t ec=config_engine(&c);
 uint64_t boot=((uint64_t)esp_random()<<32)|esp_random();engine_init(&engine,boot,&ec,cloud_enqueue,NULL);
 driving_config_t dc=driving_settings_get();driving_init(&driving,&dc,driving_event,NULL);
 twai_general_config_t g=TWAI_GENERAL_CONFIG_DEFAULT(GPIO_NUM_15,GPIO_NUM_16,TWAI_MODE_NORMAL);
 g.rx_queue_len=128;g.tx_queue_len=0;
 g.alerts_enabled=TWAI_ALERT_BUS_OFF|TWAI_ALERT_BUS_RECOVERED|TWAI_ALERT_RX_QUEUE_FULL;
 twai_timing_config_t t=TWAI_TIMING_CONFIG_500KBITS();twai_filter_config_t f=TWAI_FILTER_CONFIG_ACCEPT_ALL();
 ESP_ERROR_CHECK(twai_driver_install(&g,&t,&f));ESP_ERROR_CHECK(twai_start());
 ESP_LOGI("mobileye","Waveshare CAN 500K TX=15 RX=16; MAC=%s",network_mac());
 uint64_t flush_due=clock_mono_ms()+100;
 uint64_t heartbeat_due=clock_mono_ms()+c.heartbeat_interval_sec*1000ULL;
 uint32_t version=c.version;
 uint32_t generation=network_generation();bool was_online=network_connected()&&c.upload_enabled;
 ESP_LOGI("mobileye","Live-only: no Flash event storage, offline upload or failed-request retry");
 uint64_t health_due=clock_mono_ms()+30000;bool health_checked=false;
 for(;;) {
  c=config_get();bool online=network_connected()&&c.upload_enabled;uint32_t gen=network_generation();
  if(gen!=generation||online!=was_online) {
   memset(engine.tracker,0,sizeof(engine.tracker));driving_reset(&driving);generation=gen;was_online=online;
  }
  dc=driving_settings_get();
  if(dc.version!=driving.config.version) {driving.config=dc;driving_reset(&driving);}
  twai_message_t m;if(twai_receive(&m,pdMS_TO_TICKS(20))==ESP_OK && !m.extd&&!m.rtr) {
   gyro_diag_feed(m.identifier,m.data,m.data_length_code,clock_mono_ms(),clock_epoch_ms());
   engine_feed(&engine,m.identifier,m.data,m.data_length_code,clock_mono_ms(),clock_epoch_ms());
   if(online)driving_feed(&driving,m.identifier,m.data,m.data_length_code,clock_mono_ms(),clock_epoch_ms());
  }
  uint64_t now=clock_mono_ms();int64_t epoch=clock_epoch_ms();engine_tick(&engine,now,epoch);
  driving_tick(&driving,now);
  if(!health_checked&&now>=health_due) {web_ota_health_confirm();remote_ota_confirm_boot();health_checked=true;}
  c=config_get();if(c.version!=version) {
   engine.config=config_engine(&c);version=c.version;
   heartbeat_due=now+c.heartbeat_interval_sec*1000ULL;
  }
  event_record_t sample=engine_state(&engine,EV_STATE,now,epoch);cloud_update_sample(&sample);
  if(now>=flush_due) {engine_flush(&engine);flush_due=now+100;}
  if(now>=heartbeat_due) {
   event_record_t r=engine_state(&engine,EV_HEARTBEAT,now,epoch);store_stats_t s=cloud_live_stats();
   r.dropped_heartbeat=s.dropped[0];r.dropped_state=s.dropped[1];r.dropped_event=s.dropped[2];r.persistence_errors=s.write_errors+cloud_enqueue_errors();
   r.upload_interval_sec=c.upload_interval_sec;r.heartbeat_interval_sec=c.heartbeat_interval_sec;
   cloud_enqueue(&r,NULL);heartbeat_due=now+c.heartbeat_interval_sec*1000ULL;
   ESP_LOGI("mobileye","heartbeat: RAM pending=%lu/%lu used=%lu/%lu",(unsigned long)s.pending[0],(unsigned long)s.pending[1],(unsigned long)s.used,(unsigned long)s.capacity);
  }
  uint32_t alerts;if(twai_read_alerts(&alerts,0)==ESP_OK) {
   if(alerts&TWAI_ALERT_BUS_OFF) {ESP_LOGW("mobileye","CAN bus-off; initiating recovery");twai_initiate_recovery();}
   if(alerts&TWAI_ALERT_BUS_RECOVERED) {ESP_LOGI("mobileye","CAN recovered");twai_start();}
   if(alerts&TWAI_ALERT_RX_QUEUE_FULL) ESP_LOGW("mobileye","CAN receive queue overflow");
  }
 }
}
