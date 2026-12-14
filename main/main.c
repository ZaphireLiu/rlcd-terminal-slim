/*
 * 主循环：100 ms 一步，所有超时用计数/时间戳表达。
 *
 * 按键事件由 key.c 的采样任务投递，HTTPS 由 fetch.c 的网络任务执行；
 * 这里只做状态更新和渲染，所以刷新期间按键仍然有响应。
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs_flash.h"
#include "sdkconfig.h"

#include "app_config.h"
#include "canvas.h"
#include "fetch.h"
#include "key.h"
#include "keytest.h"
#include "net.h"
#include "rlcd.h"
#include "ui.h"
#include "vikunja.h"

static const char *TAG = "app";

#define TICK_MS 100

static vk_list_t  s_list;      /* 当前显示，内容恒定有效 */
static vk_list_t  s_next;      /* 空闲缓冲，交给网络任务写入 */
static ui_state_t s_ui;
static char       s_err[96];
static char       s_banner[128];   /* ntfy 横幅，跨刷新保留 */

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void page_next(void)
{
    s_ui.mode = UI_MODE_LIST;
    s_ui.page++;
    if (s_ui.page >= ui_page_count(&s_list)) {
        s_ui.page = 0;
    }
    ui_render(&s_ui);
}

static void clamp_page(void)
{
    const int pages = ui_page_count(&s_list);
    if (s_ui.page >= pages) {
        s_ui.page = pages - 1;
    }
    if (s_ui.page < 0) {
        s_ui.page = 0;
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

    const app_config_t *cfg = app_config_get();

    if (vk_list_init(&s_list) != ESP_OK || vk_list_init(&s_next) != ESP_OK) {
        ui_render_message("初始化失败", "内存不足，无法分配任务列表", NULL, NULL);
        ESP_LOGE(TAG, "task list allocation failed");
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    memset(&s_ui, 0, sizeof(s_ui));
    s_ui.mode = UI_MODE_LIST;
    s_ui.list   = &s_list;
    s_ui.cfg    = cfg;
    s_ui.banner = s_banner;

    if (cfg->wifi_ssid[0] == '\0' || cfg->vk_token[0] == '\0') {
        ui_render_message("配置缺失",
                          "把 main/secrets.h.example 复制为 secrets.h",
                          "填入 WiFi 与 Vikunja token 后重新编译",
                          "idf.py -p /dev/ttyACM0 flash monitor");
        ESP_LOGE(TAG, "secrets.h not configured");
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    ui_render_message("正在连接 WiFi ...", cfg->wifi_ssid, NULL, NULL);
    ESP_LOGI(TAG, "wifi ssid=%s", cfg->wifi_ssid);

    if (net_wifi_connect(cfg->wifi_ssid, cfg->wifi_pass, 30) != ESP_OK) {
        ui_render_message("WiFi 连接失败", cfg->wifi_ssid,
                          "检查热点是否 2.4GHz / 密码是否正确", "按 BOOT 键重试");
        for (;;) {
            key_event_t ev;
            if (key_next_event(&ev) && ev.id == KEY_ID_BOOT) {
                esp_restart();
            }
            vTaskDelay(pdMS_TO_TICKS(TICK_MS));
        }
    }

    ui_render_message("正在同步时间 ...", net_ip_str(), NULL, NULL);
    net_time_sync(15);

    /* 首次连接也会触发 GOT_IP，先吃掉这个事件，避免开机重复拉一次 */
    net_take_reconnect_event();

    fetch_init();

    s_ui.time_ok = net_time_valid();
    s_ui.ip      = net_ip_str();

    int     retries       = 0;
    int64_t next_fetch_ms = now_ms();
    int64_t header_next_ms = now_ms() + 60000;
    bool    want_refresh  = false;
    bool    first_fetch   = true;

    for (;;) {
        const int64_t now = now_ms();

        /* 按键：短按翻页，长按刷新。刷新在独立任务里跑，这里不会被卡住。 */
        key_event_t ev;
        while (key_next_event(&ev)) {
            if (ev.id != KEY_ID_BOOT) {
                continue;   /* KEY 键留给 M1b 的项目切换 */
            }
            if (ev.ev == KEY_EV_SHORT) {
                page_next();
            } else if (ev.ev == KEY_EV_LONG) {
                ESP_LOGI(TAG, "manual refresh");
                retries      = 0;
                want_refresh = true;
                ui_render_message("正在刷新 ...", "BOOT 长按触发", NULL, NULL);
            }
        }

        if (want_refresh && !fetch_busy()) {
            want_refresh  = false;
            next_fetch_ms = now;
        }

        /* WiFi 重连后立刻补刷一次 */
        if (net_take_reconnect_event()) {
            ESP_LOGI(TAG, "wifi reconnected, refresh now");
            retries       = 0;
            next_fetch_ms = now;
        }

        /* 发起拉取 */
        if (!fetch_busy() && now >= next_fetch_ms) {
            if (first_fetch) {
                ui_render_message("正在获取任务 ...", cfg->vk_url, NULL, NULL);
                first_fetch = false;
            }
            if (!fetch_request(&s_next)) {
                next_fetch_ms = now + 1000;
            }
        }

        /* 处理结果：成功时交换双缓冲，失败保留旧画面并显示错误 */
        fetch_result_t res;
        if (fetch_poll_result(&res)) {
            if (res.err == ESP_OK) {
                const vk_list_t old = s_list;
                s_list      = s_next;   /* 新数据上位 */
                s_next      = old;      /* 旧数据挪到空闲位，下次覆写 */
                s_ui.stale  = false;
                s_ui.status = NULL;
                retries     = 0;
                ESP_LOGI(TAG, "refreshed: %d tasks%s", s_list.count,
                         s_list.truncated ? " (truncated)" : "");
            } else {
                snprintf(s_err, sizeof(s_err), "%s",
                         res.err_msg[0] ? res.err_msg : "刷新失败");
                s_ui.stale  = true;
                s_ui.status = s_err;
                if (retries < 3) {
                    retries++;
                }
                ESP_LOGW(TAG, "refresh failed: %s", s_err);
            }

            /* 空闲缓冲可能带着失败时写了一半的数据，清掉计数；缓冲区本身复用 */
            s_next.count     = 0;
            s_next.truncated = false;

            /* 横幅只在取到新消息时更新；失败时保留上一条 */
            if (res.has_banner) {
                snprintf(s_banner, sizeof(s_banner), "%s", res.banner);
                ESP_LOGI(TAG, "banner: %s", s_banner);
            }

            s_ui.updated_at = res.fetched_at;
            s_ui.time_ok    = net_time_valid();
            s_ui.ip         = net_ip_str();
            clamp_page();
            s_ui.mode = UI_MODE_LIST;
            ui_render(&s_ui);

            /* 失败后快重试：15s -> 30s -> 回到正常周期 */
            int interval = cfg->refresh_s;
            if (retries == 1) {
                interval = 15;
            } else if (retries == 2) {
                interval = 30;
            }
            next_fetch_ms = now + (int64_t)interval * 1000;
            ESP_LOGI(TAG, "next refresh in %ds (retries=%d)", interval, retries);
            ESP_LOGD(TAG, "heap: int=%u psram=%u",
                     (unsigned)esp_get_free_heap_size(),
                     (unsigned)heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        }

        /* 每分钟重画表头时钟 */
        if (now >= header_next_ms) {
            header_next_ms += 60000;
            if (s_ui.mode == UI_MODE_LIST && !s_ui.stale) {
                ui_render(&s_ui);
            }
        }

        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}
