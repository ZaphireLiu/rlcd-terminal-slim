/*
 * 主循环：100 ms 一步，所有超时用计数/时间戳表达。
 *
 * 按键事件由 key.c 的采样任务投递，HTTPS 由 fetch.c 的网络任务执行；
 * 这里只做状态更新和渲染，所以刷新期间按键仍然有响应。
 */
#include <inttypes.h>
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
#include "batt.h"
#include "canvas.h"
#include "config_store.h"
#include "debug_serial.h"
#include "fetch.h"
#include "key.h"
#include "keytest.h"
#include "net.h"
#include "provision.h"
#include "rlcd.h"
#include "ui.h"
#include "vikunja.h"

static const char *TAG = "app";

#define TICK_MS 100

static vk_list_t  s_master;    /* 最近一次成功刷新的全量任务缓存 */
static vk_list_t  s_list;      /* 当前页面视图，内容恒定有效 */
static vk_list_t  s_next;      /* 空闲缓冲，交给网络任务写入 */
static ui_state_t s_ui;
static char       s_err[96];
static char       s_banner[128];   /* ntfy 横幅，跨刷新保留 */
static char       s_weather[64];   /* 天气文案，跨刷新保留 */
static int        s_proj_idx;      /* 当前项目索引，不持久化；开机回 0 */
static uint32_t   s_gen;           /* 请求代际：切换项目时递增，旧结果作废 */
static int        s_page_undone[CFG_MAX_PROJECTS]; /* 各页未完成数；-1 = 未知 */
static int64_t    s_banner_expires;      /* USB 模式通知过期时间；0 = 无过期 */

#define WEATHER_OK_MS    (30 * 60 * 1000LL)
#define WEATHER_RETRY_MS (5 * 60 * 1000LL)

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void page_next(void)
{
    s_ui.mode = UI_MODE_LIST;
    s_ui.page++;
    if (s_ui.page >= ui_page_count(&s_list, ui_rows_per_page(&s_ui))) {
        s_ui.page = 0;
    }
    ui_render(&s_ui);
}

static void clamp_page(void)
{
    const int pages = ui_page_count(&s_list, ui_rows_per_page(&s_ui));
    if (s_ui.page >= pages) {
        s_ui.page = pages - 1;
    }
    if (s_ui.page < 0) {
        s_ui.page = 0;
    }
}

static void format_ids(const cfg_project_t *p, char *out, size_t cap)
{
    size_t used = 0;
    if (cap == 0) {
        return;
    }
    out[0] = '\0';
    for (int i = 0; i < p->id_count && i < CFG_PROJECT_MAX_IDS; i++) {
        int n = snprintf(out + used, cap - used, "%s%" PRIu32,
                         i == 0 ? "" : ",", p->ids[i]);
        if (n < 0 || (size_t)n >= cap - used) {
            break;
        }
        used += (size_t)n;
    }
}

static bool task_matches_page(const cfg_project_t *p, uint32_t project_id)
{
    if (p->id_count <= 0) {
        return true;   /* 所有项目页 */
    }
    for (int i = 0; i < p->id_count && i < CFG_PROJECT_MAX_IDS; i++) {
        if (p->ids[i] == project_id) {
            return true;
        }
    }
    return false;
}

/* 从全量缓存重建当前页面视图（本地过滤，不发网络请求） */
static void rebuild_view(const app_config_t *cfg)
{
    s_list.count     = 0;
    s_list.total     = 0;
    s_list.truncated = s_master.truncated;
    const cfg_project_t *p = NULL;
    if (cfg->project_count > 0 && s_proj_idx >= 0 &&
        s_proj_idx < cfg->project_count) {
        p = &cfg->projects[s_proj_idx];
    }
    for (int i = 0; i < s_master.count; i++) {
        const vk_task_t *t = &s_master.items[i];
        if (p && !task_matches_page(p, t->project_id)) {
            continue;
        }
        if (s_list.count < s_list.capacity) {
            s_list.items[s_list.count++] = *t;
        } else {
            s_list.truncated = true;
        }
    }
    s_list.total = s_list.count;
}

static int active_page_index(const app_config_t *cfg)
{
    if (cfg->project_count <= 0) {
        return 0;
    }
    return (s_proj_idx >= 0 && s_proj_idx < CFG_MAX_PROJECTS) ? s_proj_idx : 0;
}

/* 切换项目：直接切缓存的本地视图，不再清空列表或重新拉取。 */
static void switch_project(const app_config_t *cfg, int idx)
{
    s_proj_idx = idx;
    s_ui.page          = 0;
    s_ui.project_name  = cfg->projects[idx].name;
    s_ui.project_all   = cfg->projects[idx].id_count == 0;
    s_ui.project_index = idx;
    s_ui.project_count = cfg->project_count;
    s_ui.total_undone  = s_page_undone[active_page_index(cfg)];

    rebuild_view(cfg);
    s_ui.mode = UI_MODE_LIST;

    char ids_buf[80];
    format_ids(&cfg->projects[idx], ids_buf, sizeof(ids_buf));
    ESP_LOGI(TAG, "switch project: %d/%d name=%s ids=[%s] cached=%d",
             idx + 1, cfg->project_count, cfg->projects[idx].name,
             ids_buf, s_list.count);
    ui_render(&s_ui);
}

static void apply_banner(const fetch_result_t *res)
{
    if (res->banner_cleared) {
        s_banner[0] = '\0';
        ESP_LOGI(TAG, "banner cleared (expired/empty)");
        return;
    }
    if (!res->has_banner) {
        return;
    }
    snprintf(s_banner, sizeof(s_banner), "%s", res->banner);
    ESP_LOGI(TAG, "banner: %s", s_banner);
}

static void apply_weather(const fetch_result_t *res, int64_t now,
                          int64_t *next_weather_ms)
{
    if (!res->weather_attempted) {
        return;
    }
    if (res->has_weather) {
        snprintf(s_weather, sizeof(s_weather), "%s", res->weather);
        *next_weather_ms = now + WEATHER_OK_MS;
        ESP_LOGI(TAG, "weather updated: %s", s_weather);
    } else {
        *next_weather_ms = now + WEATHER_RETRY_MS;
        ESP_LOGW(TAG, "weather update failed; keep previous");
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

    debug_serial_boot();

    /* 开机按住 KEY(GPIO18) 3 秒：清除配置并进入配网 */
    if (key_boot_held(50)) {
        ui_render_message("清除配置", "继续按住 KEY 3 秒", "中途松开则取消", NULL);
        if (key_boot_held(3000)) {
            ui_render_message("配置已清除", "正在重启并进入配网 ...", NULL, NULL);
            config_store_reset();
            vTaskDelay(pdMS_TO_TICKS(800));
            esp_restart();
        }
        ui_render_message("已取消", "继续使用现有配置", NULL, NULL);
        vTaskDelay(pdMS_TO_TICKS(500));
    }

    const app_config_t *cfg = app_config_get();

    /* 配网判定：
     * - 1 = 强制配网（KEY 重置 / 无可用配置）
     * - 2 = WiFi 失败：本 boot 先给一次 30s 重试机会，成功就清标志，失败进 AP */
    const uint8_t prov = config_store_provisioning_reason();
    bool need_ap = prov == CFG_PROV_FORCED;
    if (!need_ap && cfg->src != CFG_SRC_NVS &&
        (cfg->wifi_ssid[0] == '\0' || cfg->vk_token[0] == '\0')) {
        need_ap = true;
    }
    if (need_ap) {
        provision_run(cfg);   /* 不返回 */
    }

    key_start();

    if (vk_list_init(&s_master) != ESP_OK || vk_list_init(&s_list) != ESP_OK ||
        vk_list_init(&s_next) != ESP_OK) {
        ui_render_message("初始化失败", "内存不足，无法分配任务列表", NULL, NULL);
        ESP_LOGE(TAG, "task list allocation failed");
        for (;;) {
            vTaskDelay(pdMS_TO_TICKS(1000));
        }
    }

    for (int i = 0; i < CFG_MAX_PROJECTS; i++) {
        s_page_undone[i] = -1;
    }

    memset(&s_ui, 0, sizeof(s_ui));
    s_ui.mode = UI_MODE_LIST;
    s_ui.list   = &s_list;
    s_ui.cfg    = cfg;
    s_ui.banner = s_banner;
    s_ui.weather = s_weather;
    s_ui.project_name  = cfg->project_count > 0 ? cfg->projects[0].name : NULL;
    s_ui.project_all   = cfg->project_count > 0 &&
                         cfg->projects[0].id_count == 0;
    s_ui.project_index = 0;
    s_ui.project_count = cfg->project_count;
    s_ui.total_undone = s_page_undone[0];
    s_ui.battery_level = -1;
    s_ui.battery_warning = false;
    s_ui.battery_always = cfg->battery_always != 0;

    const bool usb_mode = cfg->link == CFG_LINK_USB;
    if (!usb_mode) {
        const bool was_wifi_failed = (prov == CFG_PROV_WIFI_FAILED);
        const int  attempts = was_wifi_failed ? 1 : 3;
        bool connected = false;
        for (int attempt = 1; attempt <= attempts && !connected; attempt++) {
            char line[32];
            snprintf(line, sizeof(line), "第 %d/%d 次", attempt, attempts);
            ui_render_message("正在连接 WiFi ...", cfg->wifi_ssid, line, NULL);
            ESP_LOGI(TAG, "wifi ssid=%s attempt %d/%d", cfg->wifi_ssid, attempt, attempts);
            connected = net_wifi_connect(cfg->wifi_ssid, cfg->wifi_pass, 30) == ESP_OK;
        }
        if (!connected) {
            if (was_wifi_failed) {
                /* 上一次失败后的那一次重试也没成功：进 AP，但保留 reason=2，
                 * 断电重启时还会再给 STA 一次机会 */
                ESP_LOGW(TAG, "wifi retry after failure failed, entering AP");
                ui_render_message("WiFi 连接失败", "进入配网模式",
                                  "手机连接后重新配置", NULL);
                vTaskDelay(pdMS_TO_TICKS(1500));
                provision_run(cfg);   /* 不返回 */
            } else {
                ESP_LOGE(TAG, "wifi failed, provisioning after reboot");
                config_store_set_provisioning_reason(CFG_PROV_WIFI_FAILED);
                ui_render_message("WiFi 连接失败", "正在重启进入配网模式",
                                  "手机连接后重新配置", NULL);
                vTaskDelay(pdMS_TO_TICKS(1500));
                esp_restart();
            }
        }
        if (was_wifi_failed) {
            ESP_LOGI(TAG, "wifi recovered, clearing provisioning flag");
            config_store_set_provisioning_reason(CFG_PROV_NONE);
        }

        ui_render_message("正在同步时间 ...", net_ip_str(), NULL, NULL);
        net_time_sync(15);

        /* 首次连接也会触发 GOT_IP，先吃掉这个事件，避免开机重复拉一次 */
        net_take_reconnect_event();
    } else {
        ESP_LOGI(TAG, "link=usb, waiting for PC agent");
        ui_render_message("正在等待 PC ...", "请启动 PC 端 agent", NULL, NULL);
    }

    fetch_init();

    s_ui.offline = usb_mode;
    s_ui.time_ok = net_time_valid();
    s_ui.ip      = usb_mode ? "" : net_ip_str();

    if (batt_init() == ESP_OK) {
        batt_update();
        s_ui.battery_level = batt_level();
        s_ui.battery_warning = batt_warning();
    }

    int     retries       = 0;
    int64_t next_fetch_ms = now_ms();
    int64_t next_battery_ms = now_ms() + 30000;
    int64_t time_retry_ms = now_ms() + 3600000;
    int64_t header_next_ms = now_ms() + 60000;
    int64_t next_weather_ms = 0;   /* 0 = 首次拉取时顺带更新天气 */
    bool    want_refresh  = false;
    bool    first_fetch   = true;
    bool    link_online   = !usb_mode;

    ESP_LOGI(TAG, "weather: %s",
             usb_mode ? (app_config_weather_enabled(cfg) ? "via agent" : "disabled")
                      : (app_config_weather_enabled(cfg) ? "enabled" : "disabled"));

    for (;;) {
        const int64_t now = now_ms();
        bool dirty_render = false;

        /* 电池电压：30 秒采样一次，等级变化才触发重绘 */
        if (now >= next_battery_ms) {
            next_battery_ms = now + 30000;
            if (batt_update()) {
                s_ui.battery_level = batt_level();
                s_ui.battery_warning = batt_warning();
                dirty_render = true;
            }
        }

        /* USB 模式：同步时间有效性、在线状态与异步天气/通知 */
        if (usb_mode) {
            const bool online = fetch_link_online();
            if (online != link_online) {
                link_online = online;
                s_ui.offline = !online;
                fetch_cancel_pending();
                if (online) {
                    ESP_LOGI(TAG, "pc agent online, request tasks now");
                    retries       = 0;
                    next_fetch_ms = now;
                } else {
                    ESP_LOGW(TAG, "pc agent offline");
                }
                if (s_ui.mode == UI_MODE_LIST && !s_ui.stale) {
                    dirty_render = true;
                }
            }

            char wbuf[64];
            if (fetch_poll_weather(wbuf, sizeof(wbuf))) {
                snprintf(s_weather, sizeof(s_weather), "%s", wbuf);
                ESP_LOGI(TAG, "weather updated: %s",
                         s_weather[0] ? s_weather : "(empty)");
                dirty_render = true;
            }
            char nbuf[128];
            int64_t nexp = 0;
            if (fetch_poll_notify(nbuf, sizeof(nbuf), &nexp)) {
                snprintf(s_banner, sizeof(s_banner), "%s", nbuf);
                s_banner_expires = nexp;
                ESP_LOGI(TAG, "banner: %s", s_banner[0] ? s_banner : "(empty)");
                dirty_render = true;
            }
            if (s_banner[0] && s_banner_expires > 0 && net_time_valid() &&
                time(NULL) >= s_banner_expires) {
                s_banner[0] = '\0';
                s_banner_expires = 0;
                ESP_LOGI(TAG, "banner expired");
                dirty_render = true;
            }
        }

        const bool time_ok_now = net_time_valid();
        if (time_ok_now != s_ui.time_ok) {
            s_ui.time_ok = time_ok_now;
            dirty_render = true;
        }
        if (dirty_render && s_ui.mode == UI_MODE_LIST && !s_ui.stale) {
            clamp_page();
            ui_render(&s_ui);
        }

        /* 按键：BOOT 翻页/刷新；KEY 切换项目/回默认项。都在独立任务里跑。 */
        key_event_t ev;
        while (key_next_event(&ev)) {
            if (ev.id == KEY_ID_BOOT) {
                if (ev.ev == KEY_EV_SHORT) {
                    page_next();
                } else if (ev.ev == KEY_EV_LONG) {
                    ESP_LOGI(TAG, "manual refresh");
                    retries        = 0;
                    want_refresh   = true;
                    s_ui.refreshing = true;
                    ui_render_message("正在刷新 ...", "BOOT 长按触发", NULL, NULL);
                }
            } else if (ev.id == KEY_ID_USER) {
                const int n = cfg->project_count;
                if (n <= 1) {
                    continue;
                }
                int idx = s_proj_idx;
                if (ev.ev == KEY_EV_SHORT) {
                    idx = (s_proj_idx + 1) % n;
                } else if (ev.ev == KEY_EV_LONG) {
                    idx = 0;
                }
                if (idx == s_proj_idx) {
                    continue;
                }
                switch_project(cfg, idx);
                retries       = 0;
                next_fetch_ms = now;
            }
        }

        if (want_refresh && !fetch_busy()) {
            want_refresh  = false;
            next_fetch_ms = now;
        }

        if (!usb_mode) {
            /* WiFi 重连后立刻补刷一次；时钟无效时顺便重试 SNTP */
            if (net_take_reconnect_event()) {
                ESP_LOGI(TAG, "wifi reconnected, refresh now");
                retries       = 0;
                next_fetch_ms = now;
                if (!net_time_valid()) {
                    net_time_retry();
                    time_retry_ms = now + 3600000;
                }
            }

            /* 时间无效时每小时重启一次 SNTP */
            if (!net_time_valid() && net_wifi_connected() && now >= time_retry_ms) {
                net_time_retry();
                time_retry_ms = now + 3600000;
            }
        }

        /* 发起拉取（USB 模式等 agent 在线后才发 sub） */
        const bool can_fetch = !usb_mode || link_online;
        if (can_fetch && !fetch_busy() && now >= next_fetch_ms) {
            if (first_fetch) {
                ui_render_message("正在获取任务 ...",
                                  usb_mode ? "PC agent" : cfg->vk_url, NULL, NULL);
                first_fetch = false;
            }
            const bool want_weather = !usb_mode &&
                app_config_weather_enabled(cfg) && now >= next_weather_ms;
            if (!fetch_request(&s_next, s_gen, want_weather)) {
                next_fetch_ms = now + 1000;
            }
        }

        /* 处理结果：成功时交换双缓冲，失败保留旧画面并显示错误 */
        fetch_result_t res;
        if (fetch_poll_result(&res)) {
            s_ui.refreshing = false;
            if (res.gen != s_gen) {
                /* 切换项目前的旧请求：任务列表作废，横幅是全局信息照常更新 */
                ESP_LOGI(TAG, "discard stale result (gen=%" PRIu32 " current=%" PRIu32 ")",
                         res.gen, s_gen);
                s_next.count     = 0;
                s_next.total     = 0;
                s_next.truncated = false;
                apply_banner(&res);
                apply_weather(&res, now, &next_weather_ms);
                next_fetch_ms = now;
            } else {
                if (res.err == ESP_OK) {
                    const vk_list_t old = s_master;
                    s_master    = s_next;   /* 全量缓存上位 */
                    s_next      = old;      /* 旧缓存挪到空闲位，下次覆写 */
                    const int npages = cfg->project_count > 0
                                           ? cfg->project_count : 1;
                    for (int i = 0; i < npages && i < CFG_MAX_PROJECTS; i++) {
                        if (res.page_undone[i] >= 0) {
                            s_page_undone[i] = res.page_undone[i];
                        }
                    }
                    s_ui.total_undone =
                        s_page_undone[active_page_index(cfg)];
                    rebuild_view(cfg);
                    s_ui.stale  = false;
                    s_ui.status = NULL;
                    retries     = 0;
                    ESP_LOGI(TAG, "refreshed: %d tasks%s, view=%d",
                             s_master.count,
                             s_master.truncated ? " (truncated)" : "",
                             s_list.count);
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
                s_next.total     = 0;
                s_next.truncated = false;

                /* 横幅只在取到新消息时更新；失败时保留上一条 */
                apply_banner(&res);
                apply_weather(&res, now, &next_weather_ms);

                s_ui.updated_at = res.fetched_at;
                s_ui.time_ok    = net_time_valid();
                s_ui.ip         = usb_mode ? "" : net_ip_str();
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
