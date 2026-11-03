#include "status_led.h"
#include "driver/gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

// LED2 green cathode is TXD1/GPIO17, active-low. RXD1/GPIO18 is driven
// by the isolator: never configure GPIO18 as an output to drive the blue LED.
// Keep RS485 DE/RE control low so blinking TXD1 cannot transmit on A/B.
#define LED_GREEN GPIO_NUM_17
#define RS485_ENABLE GPIO_NUM_21
esp_err_t status_led_init(void) {
 gpio_set_level(RS485_ENABLE,0);
 gpio_set_level(LED_GREEN,1);
 gpio_config_t c={.pin_bit_mask=(1ULL<<LED_GREEN)|(1ULL<<RS485_ENABLE),
  .mode=GPIO_MODE_OUTPUT,.pull_up_en=GPIO_PULLUP_DISABLE,.pull_down_en=GPIO_PULLDOWN_DISABLE};
 return gpio_config(&c);
}
void status_led_upload_start(void) {gpio_set_level(LED_GREEN,0);}
void status_led_upload_end(bool success) {
 gpio_set_level(LED_GREEN,1);
 // Two short blinks on HTTP200; three on failure. Runs only in cloud task,
 // never blocks the CAN receive/event task.
 for(int n=0;n<(success?2:3);n++) {
  vTaskDelay(pdMS_TO_TICKS(100));gpio_set_level(LED_GREEN,0);
  vTaskDelay(pdMS_TO_TICKS(100));gpio_set_level(LED_GREEN,1);
 }
}
