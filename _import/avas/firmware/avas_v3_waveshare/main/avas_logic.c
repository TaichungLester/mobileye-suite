/**
 * Task 2: AVAS 核心邏輯 — V3（單一音檔版）
 *
 * 需求（2026-06-24 更新）：
 *   - 播放範圍：1 ≤ 車速 ≤ 10 km/h 才播；停車(0) 與 >10 都靜音
 *   - 只播一個固定音檔 AW00<AW_TRACK>（客戶只要一個聲音,不輪播）
 *   - 音量可調（AW_VOLUME），上車現場依分貝量測調整
 *
 * - 每 100ms 跑一次，從 speed_queue 讀車速
 * - 上限遲滯 SPEED_MAX_HYST、離開範圍防抖 STOP_DEBOUNCE_MS（防 0/1 抖動）
 * - Watchdog：WATCHDOG_TIMEOUT_MS 沒車速 → 強制靜音(fail-safe)
 * - 只在 audio_id 變化時送命令（S24FS 循環模式下重送同首會從頭重播=爆音）
 */

#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "config.h"
#include "avas_logic.h"

static const char *TAG = "AVAS_LOGIC";

void avas_logic_task(void *pvParameters)
{
    ESP_LOGI(TAG, "Task 啟動（V3 單一音檔 AW%03d，播放範圍 %d~%d km/h）",
             AW_TRACK, SPEED_START, SPEED_MAX);

    uint8_t  current_speed    = 0;
    int64_t  last_speed_us    = esp_timer_get_time();   // watchdog 用
    int64_t  last_in_range_us = 0;                      // 最近一次在播放範圍內
    bool     playing          = false;

    avas_cmd_t cmd  = { .audio_id = 0, .volume = AW_VOLUME };
    avas_cmd_t last = { .audio_id = 0xFF, .volume = 0xFF };

    while (1) {
        // 1. 取最新車速
        uint8_t new_speed;
        if (xQueueReceive(speed_queue, &new_speed, 0) == pdPASS) {
            current_speed = new_speed;
            last_speed_us = esp_timer_get_time();
        }
        int64_t now = esp_timer_get_time();

        // 2. Watchdog：沒車速訊號 → 視同停車
        if ((now - last_speed_us) > (WATCHDOG_TIMEOUT_MS * 1000LL)) {
            current_speed = 0;
            static int warn = 0;
            if (++warn >= 30) {   // 每 3 秒警告一次
                ESP_LOGW(TAG, "Watchdog: %lld ms 沒收到車速，強制靜音",
                         (now - last_speed_us) / 1000LL);
                warn = 0;
            }
        }

        // 3. 是否在播放範圍（上限帶遲滯）
        uint8_t upper = playing ? (SPEED_MAX + SPEED_MAX_HYST) : SPEED_MAX;
        bool in_range = (current_speed >= SPEED_START) && (current_speed <= upper);
        if (in_range) last_in_range_us = now;

        // 離開範圍後維持 STOP_DEBOUNCE_MS 才真的靜音（防 0/抖動切斷聲音）
        bool keep_alive = (last_in_range_us != 0) &&
                          ((now - last_in_range_us) < (STOP_DEBOUNCE_MS * 1000LL));
        bool want_play = in_range || keep_alive;

        // 4. 決定輸出（固定播 AW_TRACK）
        if (want_play) {
            playing = true;
            cmd.audio_id = (uint8_t)AW_TRACK;
        } else {
            playing = false;
            cmd.audio_id = 0;                          // 停止/靜音
        }
        cmd.volume = AW_VOLUME;

        // 5. 送出命令
        //    播放：只在切換時送一次（循環模式下重送會從頭重播＝爆音）
        //    靜音：切換時送，之後每 STOP_REPEAT_MS 重送一次
        //          （停止是冪等的，重送無害；單一幀遺失就永遠停不下來 —— 實車已發生）
        {
            static int64_t last_send_us = 0;
            bool changed     = (cmd.audio_id != last.audio_id);
            bool repeat_stop = (cmd.audio_id == 0) &&
                               ((now - last_send_us) > (STOP_REPEAT_MS * 1000LL));
            if (changed || repeat_stop) {
                xQueueSend(cmd_queue, &cmd, 0);
                last = cmd;
                last_send_us = now;
                if (changed) ESP_LOGI(TAG, "%s", cmd.audio_id ? "→ 播放" : "→ 靜音");
                else         ESP_LOGI(TAG, "→ 靜音（重送）");
            }
        }

        vTaskDelay(pdMS_TO_TICKS(LOGIC_TASK_PERIOD_MS));
    }
}
