/*
 * 网络任务：主循环只投递「拉一次」的请求并取结果，
 * HTTPS / JSON 解析都在这个独立任务的栈上跑。
 *
 * 列表由主循环持有并用双缓冲交接：请求时把空闲那份的指针交给本任务，
 * 任务只负责填数据，不分配也不释放。一次只有一个请求在途。
 */
#include <inttypes.h>
#include <stdio.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"

#include "app_config.h"
#include "fetch.h"
#include "net.h"
#include "ntfy.h"
#include "usb_link.h"
#include "vikunja.h"
#include "weather.h"

static const char *TAG = "fetch";

#define FETCH_TASK_STACK 12288   /* 与原来跑 TLS 的 main 任务相当 */
#define FETCH_TASK_PRIO  3

typedef struct {
    vk_list_t *dst;              /* 由主循环分配，任务只写入 */
    uint32_t   project_id;       /* 0 = 不做项目过滤 */
    uint32_t   gen;              /* 请求代际，结果原样回传 */
    bool       want_weather;
} fetch_req_t;

static QueueHandle_t s_req_queue;
static QueueHandle_t s_res_queue;
static bool          s_busy;        /* 只在主任务里读写 */
static bool          s_usb_mode;    /* link=usb：委托给 usb_link */
/* 扫描器带 8 KB 行缓冲，必须放静态区：fetch 任务栈只有 12 KB，还要跑 TLS */
static ntfy_scan_t   s_ntfy_scan;

/* 有 due date 的任务；已完成的一律不取（需求：只看未完成） */
static void build_filter(const app_config_t *cfg, uint32_t project_id,
                         char *out, size_t len)
{
    int n;
    if (project_id != 0) {
        n = snprintf(out, len, "%s && done = false && project_id = %" PRIu32,
                     cfg->vk_filter, project_id);
    } else {
        n = snprintf(out, len, "%s && done = false", cfg->vk_filter);
    }
    if (n < 0 || (size_t)n >= len) {
        ESP_LOGW(TAG, "filter truncated (%d >= %u)", n, (unsigned)len);
    }
}

static void fetch_task(void *arg)
{
    (void)arg;
    for (;;) {
        fetch_req_t req;
        if (xQueueReceive(s_req_queue, &req, portMAX_DELAY) != pdTRUE) {
            continue;
        }

        const app_config_t *cfg = app_config_get();
        char filter[192];
        build_filter(cfg, req.project_id, filter, sizeof(filter));

        fetch_result_t res = { 0 };
        res.gen          = req.gen;
        res.undone_total = -1;
        ESP_LOGI(TAG, "fetch start (project_id=%" PRIu32 " gen=%" PRIu32 ")",
                 req.project_id, req.gen);
        res.err        = vk_fetch(req.dst, cfg->vk_url, cfg->vk_token, filter,
                                  res.err_msg, sizeof(res.err_msg));
        res.fetched_at = time(NULL);
        ESP_LOGI(TAG, "fetch done: %s, %d tasks", esp_err_to_name(res.err),
                 req.dst->count);

        /* 项目内全部未完成数（不含 due date 限制），失败只影响底栏数字 */
        if (res.err == ESP_OK) {
            char count_filter[64];
            if (req.project_id != 0) {
                snprintf(count_filter, sizeof(count_filter),
                         "done = false && project_id = %" PRIu32, req.project_id);
            } else {
                snprintf(count_filter, sizeof(count_filter), "done = false");
            }
            char cerr[64] = "";
            int total = -1;
            if (vk_count(cfg->vk_url, cfg->vk_token, count_filter, &total,
                         cerr, sizeof(cerr)) == ESP_OK) {
                res.undone_total = total;
                ESP_LOGI(TAG, "undone total: %d", total);
            } else {
                ESP_LOGW(TAG, "undone count failed: %s", cerr);
            }
        }

        /* Vikunja 之后顺带拉一条 ntfy；失败只影响横幅，不影响任务列表。
         * 时钟无效时 TTL 无法判断，按约定不显示横幅。 */
        if (res.err == ESP_OK && cfg->ntfy_topic[0] && net_time_valid()) {
            ntfy_scan_init(&s_ntfy_scan, time(NULL));
            if (ntfy_fetch_latest(cfg, &s_ntfy_scan) == ESP_OK && s_ntfy_scan.best.has) {
                snprintf(res.banner, sizeof(res.banner), "%s", s_ntfy_scan.best.text);
                res.has_banner = true;
            }
        }

        /* 天气独立于任务拉取结果：即使 Vikunja 失败也尝试更新 */
        if (req.want_weather && app_config_weather_enabled(cfg)) {
            res.weather_attempted = true;
            if (weather_fetch(cfg, res.weather, sizeof(res.weather)) == ESP_OK) {
                res.has_weather = true;
                ESP_LOGI(TAG, "weather: %s", res.weather);
            } else {
                ESP_LOGW(TAG, "weather update failed");
            }
        }

        xQueueSend(s_res_queue, &res, portMAX_DELAY);
    }
}

void fetch_init(void)
{
    s_usb_mode = app_config_get()->link == CFG_LINK_USB;
    if (s_usb_mode) {
        ESP_LOGI(TAG, "data source: usb agent");
        usb_link_init();
        return;
    }
    s_req_queue = xQueueCreate(1, sizeof(fetch_req_t));
    s_res_queue = xQueueCreate(1, sizeof(fetch_result_t));
    xTaskCreate(fetch_task, "fetch", FETCH_TASK_STACK, NULL, FETCH_TASK_PRIO, NULL);
}

bool fetch_request(vk_list_t *dst, uint32_t project_id, uint32_t gen,
                   bool want_weather)
{
    if (s_usb_mode) {
        return usb_link_request(dst, project_id, gen);
    }
    if (s_busy || !dst) {
        return false;
    }
    const fetch_req_t req = {
        .dst = dst, .project_id = project_id, .gen = gen,
        .want_weather = want_weather,
    };
    if (xQueueSend(s_req_queue, &req, 0) != pdTRUE) {
        return false;
    }
    s_busy = true;
    return true;
}

bool fetch_busy(void)
{
    if (s_usb_mode) {
        return usb_link_busy();
    }
    return s_busy;
}

bool fetch_poll_result(fetch_result_t *out)
{
    if (s_usb_mode) {
        return usb_link_poll_result(out);
    }
    if (!s_busy || xQueueReceive(s_res_queue, out, 0) != pdTRUE) {
        return false;
    }
    s_busy = false;
    return true;
}

void fetch_cancel_pending(void)
{
    if (s_usb_mode) {
        usb_link_cancel();
    }
}

bool fetch_link_online(void)
{
    if (s_usb_mode) {
        return usb_link_online();
    }
    return true;
}

bool fetch_poll_weather(char *out, size_t out_len)
{
    return s_usb_mode ? usb_link_poll_weather(out, out_len) : false;
}

bool fetch_poll_notify(char *out, size_t out_len, int64_t *expires_at)
{
    return s_usb_mode ? usb_link_poll_notify(out, out_len, expires_at) : false;
}
