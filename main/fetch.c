/*
 * 网络任务：主循环只投递「拉一次」的请求并取结果，
 * HTTPS / JSON 解析都在这个独立任务的栈上跑。
 *
 * 列表由主循环持有并用双缓冲交接：请求时把空闲那份的指针交给本任务，
 * 任务只负责填数据，不分配也不释放。一次只有一个请求在途。
 */
#include <stdio.h>
#include <time.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"

#include "app_config.h"
#include "fetch.h"
#include "ntfy.h"
#include "vikunja.h"

static const char *TAG = "fetch";

#define FETCH_TASK_STACK 12288   /* 与原来跑 TLS 的 main 任务相当 */
#define FETCH_TASK_PRIO  3

typedef struct {
    vk_list_t *dst;              /* 由主循环分配，任务只写入 */
} fetch_req_t;

static QueueHandle_t s_req_queue;
static QueueHandle_t s_res_queue;
static bool          s_busy;        /* 只在主任务里读写 */
static time_t        s_ntfy_since;  /* 只在网络任务里读写 */

/* 有 due date 的任务；已完成的一律不取（需求：只看未完成） */
static void build_filter(const app_config_t *cfg, char *out, size_t len)
{
    snprintf(out, len, "%s && done = false", cfg->vk_filter);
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
        char filter[160];
        build_filter(cfg, filter, sizeof(filter));

        fetch_result_t res = { 0 };
        ESP_LOGI(TAG, "fetch start");
        res.err        = vk_fetch(req.dst, cfg->vk_url, cfg->vk_token, filter,
                                  res.err_msg, sizeof(res.err_msg));
        res.fetched_at = time(NULL);
        ESP_LOGI(TAG, "fetch done: %s, %d tasks", esp_err_to_name(res.err),
                 req.dst->count);

        /* Vikunja 之后顺带拉一条 ntfy；失败只影响横幅，不影响任务列表 */
        if (res.err == ESP_OK && cfg->ntfy_topic[0]) {
            char text[sizeof(res.banner)];
            time_t t = 0;
            if (ntfy_fetch_latest(cfg, s_ntfy_since, text, sizeof(text), &t) == ESP_OK &&
                text[0]) {
                snprintf(res.banner, sizeof(res.banner), "%s", text);
                res.has_banner = true;
                if (t > 0) {
                    s_ntfy_since = t;
                }
            }
        }

        xQueueSend(s_res_queue, &res, portMAX_DELAY);
    }
}

void fetch_init(void)
{
    s_req_queue = xQueueCreate(1, sizeof(fetch_req_t));
    s_res_queue = xQueueCreate(1, sizeof(fetch_result_t));
    xTaskCreate(fetch_task, "fetch", FETCH_TASK_STACK, NULL, FETCH_TASK_PRIO, NULL);
}

bool fetch_request(vk_list_t *dst)
{
    if (s_busy || !dst) {
        return false;
    }
    const fetch_req_t req = { .dst = dst };
    if (xQueueSend(s_req_queue, &req, 0) != pdTRUE) {
        return false;
    }
    s_busy = true;
    return true;
}

bool fetch_busy(void)
{
    return s_busy;
}

bool fetch_poll_result(fetch_result_t *out)
{
    if (!s_busy || xQueueReceive(s_res_queue, out, 0) != pdTRUE) {
        return false;
    }
    s_busy = false;
    return true;
}
