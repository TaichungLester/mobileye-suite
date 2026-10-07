#include <assert.h>
#include <stdio.h>
#include "../main/status_led.c"
static int levels[64],low_count;
static unsigned delays;
esp_err_t gpio_set_level(int pin,int level) {
 assert(pin==17||pin==21);levels[pin]=level;
 if(pin==17&&!level)low_count++;
 return ESP_OK;
}
esp_err_t gpio_config(const gpio_config_t *c) {
 assert(c->pin_bit_mask==((1ULL<<17)|(1ULL<<21)));
 assert(c->mode==GPIO_MODE_OUTPUT);
 return ESP_OK;
}
void vTaskDelay(unsigned t) {delays+=t;}
int main(void) {
 assert(status_led_init()==ESP_OK);assert(levels[17]==1&&levels[21]==0);
 status_led_upload_start();assert(levels[17]==0&&levels[21]==0);
 low_count=0;status_led_upload_end(true);
 assert(low_count==2&&levels[17]==1&&levels[21]==0&&delays==400);
 low_count=0;delays=0;status_led_upload_end(false);
 assert(low_count==3&&levels[17]==1&&levels[21]==0&&delays==600);
 puts("PASS green active-low / success 2 blinks / failure 3 blinks / RS485 disabled / RX untouched");
 return 0;
}
