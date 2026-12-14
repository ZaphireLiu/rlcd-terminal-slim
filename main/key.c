/*
 * 非阻塞按键事件：5 ms 采样任务 + 每键独立计时。
 *
 * 短按在“松开去抖完成”时判定，长按在按住达到阈值时立即判定；
 * 长按判定后松手不会再补一个短按。事件放进队列，由主循环按自己的
 * 节奏取走，因此刷新、联网等耗时操作不会吞掉按键。
 */
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_timer.h"

#include "key.h"

static const char *TAG = "key";

#define KEY_POLL_MS       5     /* 采样周期 */
#define KEY_DEBOUNCE_MS   10    /* 电平稳定这么久才算按下/松开 */
#define KEY_TAP_MIN_MS    20    /* 至少按住这么久才算短按，滤掉毛刺 */
#define KEY_LONG_PRESS_MS 800   /* 按住超过这个时长算长按 */
#define KEY_QUEUE_LEN     16

typedef struct {
    gpio_num_t  gpio;
    const char *name;
    bool        down;        /* 去抖后的按下状态 */
    bool        long_fired;
    int         low_ms;      /* 连续低电平累计 */
    int         high_ms;     /* 连续高电平累计 */
    int64_t     down_us;     /* 去抖后的按下时刻 */
} key_hw_t;

static key_hw_t s_keys[KEY_ID_COUNT] = {
    [KEY_ID_BOOT] = { .gpio = GPIO_NUM_0,  .name = "BOOT" },
    [KEY_ID_USER] = { .gpio = GPIO_NUM_18, .name = "KEY"  },
};

static QueueHandle_t s_queue;

void key_init(void)
{
    uint64_t mask = 0;
    for (int i = 0; i < KEY_ID_COUNT; i++) {
        mask |= 1ULL << s_keys[i].gpio;
    }
    const gpio_config_t io = {
        .pin_bit_mask = mask,
        .mode         = GPIO_MODE_INPUT,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type    = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
}

static void key_scan(key_hw_t *k, key_id_t id, int64_t now_us)
{
    const bool low = (gpio_get_level(k->gpio) == 0);

    if (low) {
        k->high_ms = 0;
        if (!k->down) {
            k->low_ms += KEY_POLL_MS;
            if (k->low_ms >= KEY_DEBOUNCE_MS) {
                k->down       = true;
                k->long_fired = false;
                k->down_us    = now_us - (int64_t)k->low_ms * 1000;
            }
        } else if (!k->long_fired &&
                   (now_us - k->down_us) / 1000 >= KEY_LONG_PRESS_MS) {
            k->long_fired = true;
            const key_event_t ev = {
                .id = id, .ev = KEY_EV_LONG, .held_ms = KEY_LONG_PRESS_MS,
            };
            xQueueSend(s_queue, &ev, 0);
            ESP_LOGI(TAG, "%s 长按", k->name);
        }
    } else {
        k->low_ms = 0;
        if (k->down) {
            k->high_ms += KEY_POLL_MS;
            if (k->high_ms >= KEY_DEBOUNCE_MS) {   /* 松开去抖 */
                const uint32_t held = (uint32_t)((now_us - k->down_us) / 1000);
                k->down = false;
                if (!k->long_fired && held >= KEY_TAP_MIN_MS) {
                    const key_event_t ev = {
                        .id = id, .ev = KEY_EV_SHORT, .held_ms = held,
                    };
                    xQueueSend(s_queue, &ev, 0);
                    ESP_LOGI(TAG, "%s 短按 %ums", k->name, (unsigned)held);
                }
            }
        }
    }
}

static void key_task(void *arg)
{
    (void)arg;
    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(KEY_POLL_MS));
        const int64_t now = esp_timer_get_time();
        for (int i = 0; i < KEY_ID_COUNT; i++) {
            key_scan(&s_keys[i], (key_id_t)i, now);
        }
    }
}

void key_start(void)
{
    s_queue = xQueueCreate(KEY_QUEUE_LEN, sizeof(key_event_t));
    xTaskCreate(key_task, "key", 3072, NULL, 5, NULL);
}

bool key_next_event(key_event_t *out)
{
    return s_queue && xQueueReceive(s_queue, out, 0) == pdTRUE;
}

bool key_boot_held(uint32_t ms)
{
    const gpio_num_t gpio = s_keys[KEY_ID_USER].gpio;
    if (gpio_get_level(gpio) != 0) {
        return false;
    }
    for (uint32_t waited = 0; waited < ms; waited += 50) {
        vTaskDelay(pdMS_TO_TICKS(50));
        if (gpio_get_level(gpio) != 0) {
            return false;
        }
    }
    return true;
}
