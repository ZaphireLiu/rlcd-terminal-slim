#include <stdio.h>
#include <string.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include "canvas.h"
#include "keytest.h"
#include "net.h"
#include "rlcd.h"
#include "ui.h"
#include "vikunja.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef APP_WIFI_SSID
#define APP_WIFI_SSID ""
#endif
#ifndef APP_WIFI_PASSWORD
#define APP_WIFI_PASSWORD ""
#endif
#ifndef APP_VIKUNJA_TOKEN
#define APP_VIKUNJA_TOKEN ""
#endif

static const char *TAG = "app";

#define KEY_GPIO           GPIO_NUM_0   /* BOOT 键：短按翻页，长按刷新 */
#define KEY_POLL_MS        5            /* 按键轮询周期 */
#define KEY_DEBOUNCE_MS    10           /* 电平稳定这么久才算一次按下/松开 */
#define KEY_TAP_MIN_MS     20           /* 至少按住这么久才算短按，滤掉毛刺 */
#define KEY_LONG_PRESS_MS  800          /* 按住超过这个时长算长按 */
#define KEY_EVT_QUEUE_LEN  4

typedef enum {
    KEY_EVT_SHORT = 1,
    KEY_EVT_LONG  = 2,
} key_evt_t;

static QueueHandle_t s_key_q;

static vk_list_t s_list;
static ui_state_t s_ui;
static char s_err[96];

static void key_init(void)
{
    gpio_config_t io = { 0 };
    io.pin_bit_mask = 1ULL << KEY_GPIO;
    io.mode         = GPIO_MODE_INPUT;
    io.pull_up_en   = GPIO_PULLUP_ENABLE;
    io.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io.intr_type    = GPIO_INTR_DISABLE;
    gpio_config(&io);
}

static bool key_pressed(void)
{
    if (gpio_get_level(KEY_GPIO) == 0) {
        vTaskDelay(pdMS_TO_TICKS(40));
        if (gpio_get_level(KEY_GPIO) == 0) {
            while (gpio_get_level(KEY_GPIO) == 0) {
                vTaskDelay(pdMS_TO_TICKS(20));
            }
            return true;
        }
    }
    return false;
}

/*
 * 独立按键任务：5 ms 采样，短按/长按都投递到队列。
 * 好处是刷新（几秒的 HTTP）期间按下也不会丢，回来后照样翻页/刷新。
 */
static void key_task(void *arg)
{
    (void)arg;
    bool    down       = false;
    bool    long_fired = false;
    int     low_ms     = 0;      /* 连续低电平累计 */
    int     high_ms    = 0;      /* 连续高电平累计 */
    int64_t down_us    = 0;

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(KEY_POLL_MS));

        const bool    low = (gpio_get_level(KEY_GPIO) == 0);
        const int64_t now = esp_timer_get_time();

        if (low) {
            high_ms = 0;
            if (!down) {
                low_ms += KEY_POLL_MS;
                if (low_ms >= KEY_DEBOUNCE_MS) {
                    down       = true;
                    long_fired = false;
                    down_us    = now - (int64_t)low_ms * 1000;
                }
            } else if (!long_fired &&
                       (now - down_us) / 1000 >= KEY_LONG_PRESS_MS) {
                long_fired = true;
                key_evt_t evt = KEY_EVT_LONG;
                xQueueSend(s_key_q, &evt, 0);
                ESP_LOGI(TAG, "BOOT 长按");
            }
        } else {
            low_ms = 0;
            if (down) {
                high_ms += KEY_POLL_MS;
                if (high_ms >= KEY_DEBOUNCE_MS) {   /* 松开去抖 */
                    const uint32_t held = (uint32_t)((now - down_us) / 1000);
                    down = false;
                    if (!long_fired && held >= KEY_TAP_MIN_MS) {
                        key_evt_t evt = KEY_EVT_SHORT;
                        xQueueSend(s_key_q, &evt, 0);
                        ESP_LOGI(TAG, "BOOT 短按 %ums", (unsigned)held);
                    }
                }
            }
        }
    }
}

static void key_start(void)
{
    s_key_q = xQueueCreate(KEY_EVT_QUEUE_LEN, sizeof(key_evt_t));
    xTaskCreate(key_task, "key", 3072, NULL, 5, NULL);
}

/* 有 due date 的任务；若隐藏已完成，则让服务端只返回未完成的（响应体从 62KB 降到 12KB） */
static void build_filter(char *out, size_t len)
{
#ifdef CONFIG_APP_HIDE_DONE
    snprintf(out, len, "%s && done = false", CONFIG_APP_VIKUNJA_FILTER);
#else
    snprintf(out, len, "%s", CONFIG_APP_VIKUNJA_FILTER);
#endif
}

static bool refresh(void)
{
    char filter[128];
    build_filter(filter, sizeof(filter));

    s_err[0] = '\0';
    esp_err_t e = vk_fetch(&s_list, CONFIG_APP_VIKUNJA_URL, APP_VIKUNJA_TOKEN,
                           filter, s_err, sizeof(s_err));
    s_ui.updated_at = time(NULL);
    s_ui.time_ok    = net_time_valid();
    s_ui.ip         = net_ip_str();
    if (s_ui.page >= ui_page_count(&s_list)) {
        s_ui.page = 0;
    }

    if (e == ESP_OK) {
        s_ui.stale  = false;
        s_ui.status = NULL;
        ESP_LOGI(TAG, "refreshed: %d tasks%s", s_list.count,
                 s_list.truncated ? " (truncated)" : "");
    } else {
        s_ui.stale  = true;
        s_ui.status = s_err[0] ? s_err : "刷新失败";
        ESP_LOGW(TAG, "refresh failed: %s", s_err);
    }
    ui_render(&s_ui);
    return e == ESP_OK;
}

static void page_next(void)
{
    s_ui.page++;
    if (s_ui.page >= ui_page_count(&s_list)) {
        s_ui.page = 0;
    }
    ui_render(&s_ui);
}

/* 刷新期间攒下的按键事件：短按照常翻页，长按直接丢掉（刚刷过） */
static void key_handle_pending(void)
{
    key_evt_t evt;
    while (xQueueReceive(s_key_q, &evt, 0) == pdTRUE) {
        if (evt == KEY_EVT_SHORT) {
            page_next();
        }
    }
}

/* 等待 seconds 秒；返回 0=时间到，1=长按要求刷新，2=WiFi 重连 */
static int wait_seconds(int seconds)
{
    const int64_t deadline    = esp_timer_get_time() + (int64_t)seconds * 1000000;
    int64_t       next_minute = esp_timer_get_time() + 60 * 1000000LL;

    for (;;) {
        key_evt_t evt;
        if (xQueueReceive(s_key_q, &evt, pdMS_TO_TICKS(200)) == pdTRUE) {
            if (evt == KEY_EVT_LONG) {
                ui_render_message("正在刷新 ...", "BOOT 长按触发", NULL, NULL);
                return 1;
            }
            page_next();
            continue;
        }

        if (net_take_reconnect_event()) {
            return 2;
        }

        const int64_t now = esp_timer_get_time();
        if (now >= deadline) {
            return 0;
        }
        if (now >= next_minute) {
            next_minute += 60 * 1000000LL;
            if (!s_ui.stale) {
                ui_render(&s_ui);      /* 每分钟刷新表头时钟 */
            }
        }
    }
}

void app_main(void)
{
#if CONFIG_APP_MODE_KEYTEST
    keytest_run();
    return;
#endif

    setenv("TZ", "CST-8", 1);
    tzset();

    esp_err_t nvs = nvs_flash_init();
    if (nvs == ESP_ERR_NVS_NO_FREE_PAGES || nvs == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        nvs_flash_erase();
        nvs_flash_init();
    }

    cv_init();
    rlcd_init();
    key_init();
    key_start();

    vk_list_init(&s_list);
    memset(&s_ui, 0, sizeof(s_ui));
    s_ui.list = &s_list;

    if (strlen(APP_WIFI_SSID) == 0 || strlen(APP_VIKUNJA_TOKEN) == 0) {
        ui_render_message("配置缺失",
                          "把 main/secrets.h.example 复制为 secrets.h",
                          "填入 WiFi 与 Vikunja token 后重新编译",
                          "idf.py -p /dev/ttyACM0 flash monitor");
        ESP_LOGE(TAG, "secrets.h not configured");
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    ui_render_message("正在连接 WiFi ...", APP_WIFI_SSID, NULL, NULL);
    ESP_LOGI(TAG, "wifi ssid=%s", APP_WIFI_SSID);

    if (net_wifi_connect(APP_WIFI_SSID, APP_WIFI_PASSWORD, 30) != ESP_OK) {
        ui_render_message("WiFi 连接失败", APP_WIFI_SSID,
                          "检查热点是否 2.4GHz / 密码是否正确", "按 BOOT 键重试");
        while (1) {
            vTaskDelay(pdMS_TO_TICKS(1000));
            if (key_pressed()) {
                esp_restart();
            }
        }
    }

    ui_render_message("正在同步时间 ...", net_ip_str(), NULL, NULL);
    net_time_sync(15);

    ui_render_message("正在获取任务 ...", CONFIG_APP_VIKUNJA_URL, NULL, NULL);

    /* 首次连接也会触发 GOT_IP，先吃掉这个事件，避免开机重复拉一次 */
    net_take_reconnect_event();

    int retries = refresh() ? 0 : 1;

    /* 开机连网/首次拉取期间的按键：短按翻页，长按丢弃 */
    key_handle_pending();

    while (1) {
        /* 失败后快重试：15s -> 30s -> 回到正常周期 */
        int interval = CONFIG_APP_REFRESH_SECONDS;
        if (retries == 1) {
            interval = 15;
        } else if (retries == 2) {
            interval = 30;
        }
        ESP_LOGI(TAG, "next refresh in %ds (retries=%d)", interval, retries);

        int why = wait_seconds(interval);
        if (why == 1) {
            ESP_LOGI(TAG, "manual refresh");
            retries = 0;
        } else if (why == 2) {
            ESP_LOGI(TAG, "wifi reconnected, refresh now");
            retries = 0;
        }

        if (refresh()) {
            retries = 0;
        } else if (retries < 3) {
            retries++;
        }

        /* 刷新这几秒里按下的键不要丢 */
        key_handle_pending();
    }
}
