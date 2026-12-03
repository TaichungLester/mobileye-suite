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
#include "driver/twai.h"
#include "nvs_flash.h"
#include "esp_log.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// 1=序列埠印出防夾 CAN：內容有變化就印，另外每秒印一包。現場測試用，正式版設 0。
#define ANTIPINCH_LOG_FRAMES 1

static event_engine_t engine;
static void log_frame(const twai_message_t *m,uint64_t now) {
#if ANTIPINCH_LOG_FRAMES
 static uint8_t last[8];static uint8_t last_bits;static uint64_t last_ms;static bool any;
 // counter 每包都在跳，比較內容時遮掉它，避免每包都算「有變化」
 uint8_t masked[8];memcpy(masked,m->data,8);masked[AP_COUNTER_BYTE]&=~AP_COUNTER_MASK;
 event_record_t s=engine_state(&engine,EV_STATE,now,0);
 bool changed=!any||memcmp(last,masked,8)||last_bits!=s.fault_bits;
 if(!changed&&now-last_ms<1000) return;
 ESP_LOGI("antipinch","%08lX %02X %02X %02X %02X %02X %02X %02X %02X fault=%d stuck=%d cnt=%u skip=%lu frames=%lu%s",
  (unsigned long)m->identifier,m->data[0],m->data[1],m->data[2],m->data[3],m->data[4],m->data[5],m->data[6],m->data[7],
  (s.fault_bits&AP_FB_CAMERA)!=0,(s.fault_bits&AP_FB_STUCK)!=0,s.counter,(unsigned long)s.counter_skips,(unsigned long)s.frames,changed?" *changed":"");
 memcpy(last,masked,8);last_bits=s.fault_bits;last_ms=now;any=true;
#else
 (void)m;(void)now;
#endif
}
void app_main(void) {
 esp_err_t err=nvs_flash_init();
 // Do not silently erase credentials or settings if NVS is incompatible/full.
 ESP_ERROR_CHECK(err);ESP_ERROR_CHECK(status_led_init());ESP_ERROR_CHECK(config_init());ESP_ERROR_CHECK(clock_init());
 ESP_ERROR_CHECK(network_init());ESP_ERROR_CHECK(remote_ota_init());ESP_ERROR_CHECK(cloud_init());
 app_config_t c=config_get();engine_config_t ec=config_engine(&c);
 uint64_t boot=((uint64_t)esp_random()<<32)|esp_random();engine_init(&engine,boot,&ec,cloud_enqueue,NULL);
 // 只聽模式：不送幀、不回 ACK，不干擾車身 CAN；車上需有其他節點回 ACK。
 twai_general_config_t g=TWAI_GENERAL_CONFIG_DEFAULT(GPIO_NUM_15,GPIO_NUM_16,TWAI_MODE_LISTEN_ONLY);
 g.rx_queue_len=64;g.tx_queue_len=0;
 g.alerts_enabled=TWAI_ALERT_BUS_OFF|TWAI_ALERT_BUS_RECOVERED|TWAI_ALERT_RX_QUEUE_FULL;
 // 硬體濾波只收 0x18FFA1D9：單一濾波器下 29-bit ID 位於 code[31:3]
 twai_timing_config_t t=TWAI_TIMING_CONFIG_250KBITS();
 twai_filter_config_t f={.acceptance_code=AP_CAN_ID<<3,.acceptance_mask=0x7,.single_filter=true};
 ESP_ERROR_CHECK(twai_driver_install(&g,&t,&f));ESP_ERROR_CHECK(twai_start());
 ESP_LOGI("antipinch","Waveshare CAN 250K listen-only TX=15 RX=16 ID=0x%08lX; MAC=%s",(unsigned long)AP_CAN_ID,network_mac());
 uint64_t flush_due=clock_mono_ms()+100;
 uint64_t heartbeat_due=clock_mono_ms()+c.heartbeat_interval_sec*1000ULL;
 uint32_t version=c.version;
 uint32_t generation=network_generation();bool was_online=network_connected()&&c.upload_enabled;
 ESP_LOGI("antipinch","Live-only: no Flash event storage, offline upload or failed-request retry");
 uint64_t health_due=clock_mono_ms()+30000;bool health_checked=false;
 for(;;) {
  c=config_get();bool online=network_connected()&&c.upload_enabled;uint32_t gen=network_generation();
  if(gen!=generation||online!=was_online) {
   memset(engine.tracker,0,sizeof(engine.tracker));generation=gen;was_online=online;
  }
  twai_message_t m;if(twai_receive(&m,pdMS_TO_TICKS(20))==ESP_OK && !m.rtr) {
   uint64_t now=clock_mono_ms();
   engine_feed(&engine,m.identifier,m.extd,m.data,m.data_length_code,now,clock_epoch_ms());
   if(m.extd&&m.identifier==AP_CAN_ID)log_frame(&m,now);
  }
  uint64_t now=clock_mono_ms();int64_t epoch=clock_epoch_ms();engine_tick(&engine,now,epoch);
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
   ESP_LOGI("antipinch","heartbeat: can=%d fault_bits=%u frames=%lu skip=%lu RAM pending=%lu/%lu",r.can_valid_mask!=0,r.fault_bits,
    (unsigned long)r.frames,(unsigned long)r.counter_skips,(unsigned long)s.pending[0],(unsigned long)s.pending[1]);
  }
  uint32_t alerts;if(twai_read_alerts(&alerts,0)==ESP_OK) {
   if(alerts&TWAI_ALERT_BUS_OFF) {ESP_LOGW("antipinch","CAN bus-off; initiating recovery");twai_initiate_recovery();}
   if(alerts&TWAI_ALERT_BUS_RECOVERED) {ESP_LOGI("antipinch","CAN recovered");twai_start();}
   if(alerts&TWAI_ALERT_RX_QUEUE_FULL) ESP_LOGW("antipinch","CAN receive queue overflow");
  }
 }
}
