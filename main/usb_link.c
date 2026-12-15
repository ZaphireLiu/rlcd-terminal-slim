/*
 * USB agent 协议任务：字节流分帧解析 + JSON 消息分发。
 *
 * 与日志共用 USB Serial/JTAG：日志是原始文本，协议帧以 STX/ETX 包裹；
 * agent 只向本任务发送帧，本任务向 agent 发送很小的控制帧。
 * 入站读取必须用字节流 read()，不能用 fgets（长行会被驱动拆成多段）。
 */
#include <inttypes.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <time.h>
#include <unistd.h>

#include "sdkconfig.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "cJSON.h"

#include "app_config.h"
#include "usb_link.h"
#include "usb_proto.h"
#include "vikunja.h"
#include "vikunja_parse.h"

static const char *TAG = "usblink";

#define USB_LINK_STACK       12288
#define USB_LINK_PRIO        3
#define USB_HB_TIMEOUT_MS    30000
#define USB_FRAME_MAX        USB_PROTO_MAX_PAYLOAD
#define USB_WEATHER_LEN      64
#define USB_NOTIFY_LEN       128

static char           *s_frame_buf;
static SemaphoreHandle_t s_mux;
static SemaphoreHandle_t s_tx_mux;
static QueueHandle_t  s_res_queue;

static vk_list_t      *s_dst;
static bool            s_pending;

static bool            s_have_rx;
static int64_t         s_last_rx_ms;

static char            s_weather[USB_WEATHER_LEN];
static uint32_t        s_weather_seq;
static uint32_t        s_weather_consumed;

static char            s_notify[USB_NOTIFY_LEN];
static int64_t         s_notify_expires;
static uint32_t        s_notify_seq;
static uint32_t        s_notify_consumed;

static int64_t now_ms(void)
{
    return esp_timer_get_time() / 1000;
}

static void lock(void)
{
    if (s_mux) {
        xSemaphoreTake(s_mux, portMAX_DELAY);
    }
}

static void unlock(void)
{
    if (s_mux) {
        xSemaphoreGive(s_mux);
    }
}

static bool send_json(const char *json)
{
    if (!json || !s_tx_mux) {
        return false;
    }
    char frame[512];
    const int n = usb_proto_encode(json, strlen(json), frame, sizeof(frame));
    if (n < 0) {
        ESP_LOGW(TAG, "tx frame too large");
        return false;
    }
    bool ok = true;
    xSemaphoreTake(s_tx_mux, portMAX_DELAY);
    int off = 0;
    while (off < n) {
        const ssize_t w = write(STDOUT_FILENO, frame + off, (size_t)(n - off));
        if (w <= 0) {
            ok = false;
            break;
        }
        off += (int)w;
    }
    xSemaphoreGive(s_tx_mux);
    return ok;
}

static void sync_time_from(const cJSON *ts)
{
    if (!cJSON_IsNumber(ts)) {
        return;
    }
    const double v = ts->valuedouble;
    if (v < 1700000000.0) {
        return;
    }
    const time_t t = (time_t)v;
    const time_t now = time(NULL);
    if (llabs((long long)now - (long long)t) > 1) {
        const struct timeval tv = { .tv_sec = t, .tv_usec = 0 };
        settimeofday(&tv, NULL);
        ESP_LOGI(TAG, "time synced from agent: %lld", (long long)t);
    }
}

static void handle_tasks(cJSON *root, const char *payload)
{
    const cJSON *gen_it    = cJSON_GetObjectItemCaseSensitive(root, "gen");
    const cJSON *err_it    = cJSON_GetObjectItemCaseSensitive(root, "error");
    const cJSON *undone_it = cJSON_GetObjectItemCaseSensitive(root, "total_undone");
    const cJSON *undone_proj_it =
        cJSON_GetObjectItemCaseSensitive(root, "undone_projects");
    const cJSON *undone_trunc_it =
        cJSON_GetObjectItemCaseSensitive(root, "undone_truncated");
    const cJSON *at_it     = cJSON_GetObjectItemCaseSensitive(root, "fetched_at");

    lock();
    const bool pending = s_pending;
    vk_list_t *dst = s_dst;
    unlock();
    if (!pending || !dst) {
        ESP_LOGD(TAG, "tasks frame without pending request, dropped");
        return;
    }

    fetch_result_t res = { 0 };
    res.gen          = cJSON_IsNumber(gen_it) ? (uint32_t)gen_it->valuedouble : 0;
    res.undone_total = -1;
    for (int i = 0; i < CFG_MAX_PROJECTS; i++) {
        res.page_undone[i] = -1;
    }
    res.fetched_at   = cJSON_IsNumber(at_it) ? (time_t)at_it->valuedouble : time(NULL);

    const char *err = (cJSON_IsString(err_it) && err_it->valuestring)
                          ? err_it->valuestring : "";
    if (err[0]) {
        res.err = ESP_FAIL;
        snprintf(res.err_msg, sizeof(res.err_msg), "%s", err);
    } else {
        dst->count     = 0;
        dst->total     = 0;
        dst->truncated = false;
        const int parsed = vk_parse_page(dst, payload, NULL);
        if (parsed < 0) {
            res.err = ESP_ERR_INVALID_RESPONSE;
            snprintf(res.err_msg, sizeof(res.err_msg), "JSON 解析失败");
        } else {
            res.err = ESP_OK;
            if (cJSON_IsNumber(undone_it)) {
                res.undone_total = undone_it->valueint;
            }
            const app_config_t *cfg = app_config_get();
            const int npages = cfg->project_count > 0 ? cfg->project_count : 1;
            const bool truncated = cJSON_IsTrue(undone_trunc_it);
            if (!truncated && cJSON_IsArray(undone_proj_it)) {
                for (int i = 0; i < npages && i < CFG_MAX_PROJECTS; i++) {
                    res.page_undone[i] = 0;
                }
                const cJSON *pid = NULL;
                cJSON_ArrayForEach(pid, undone_proj_it)
                {
                    if (!cJSON_IsNumber(pid)) {
                        continue;
                    }
                    const uint32_t id = (uint32_t)pid->valuedouble;
                    if (cfg->project_count <= 0) {
                        res.page_undone[0]++;
                        continue;
                    }
                    for (int i = 0; i < npages && i < CFG_MAX_PROJECTS; i++) {
                        const cfg_project_t *p = &cfg->projects[i];
                        if (p->id_count <= 0) {
                            res.page_undone[i]++;
                            continue;
                        }
                        for (int k = 0; k < p->id_count &&
                                        k < CFG_PROJECT_MAX_IDS; k++) {
                            if (p->ids[k] == id) {
                                res.page_undone[i]++;
                                break;
                            }
                        }
                    }
                }
            } else if (cfg->project_count <= 0 &&
                       cJSON_IsNumber(undone_it)) {
                res.page_undone[0] = undone_it->valueint;
            }
            /* 截断时所有项目页仍可用全局 total_undone */
            if (truncated && cJSON_IsNumber(undone_it)) {
                for (int i = 0; i < npages && i < CFG_MAX_PROJECTS; i++) {
                    if (cfg->project_count <= 0 ||
                        cfg->projects[i].id_count <= 0) {
                        res.page_undone[i] = undone_it->valueint;
                    }
                }
            }
        }
    }

    ESP_LOGI(TAG, "tasks result: gen=%u err=%s tasks=%d total=%d undone=%d page1=%d",
             (unsigned)res.gen, esp_err_to_name(res.err),
             dst->count, dst->total, res.undone_total, res.page_undone[0]);
    xQueueSend(s_res_queue, &res, portMAX_DELAY);
}

static void handle_notify(cJSON *root)
{
    const cJSON *text_it = cJSON_GetObjectItemCaseSensitive(root, "text");
    const cJSON *exp_it  = cJSON_GetObjectItemCaseSensitive(root, "expires_at");
    const char *text = (cJSON_IsString(text_it) && text_it->valuestring)
                           ? text_it->valuestring : "";
    const int64_t exp = cJSON_IsNumber(exp_it) ? (int64_t)exp_it->valuedouble : 0;

    lock();
    if (strcmp(s_notify, text) != 0 || s_notify_expires != exp) {
        snprintf(s_notify, sizeof(s_notify), "%s", text);
        s_notify_expires = exp;
        s_notify_seq++;
    }
    unlock();
}

static void handle_sys(cJSON *root)
{
    const cJSON *w_it = cJSON_GetObjectItemCaseSensitive(root, "weather");
    if (!cJSON_IsString(w_it) || !w_it->valuestring) {
        return;
    }
    lock();
    if (strcmp(s_weather, w_it->valuestring) != 0) {
        snprintf(s_weather, sizeof(s_weather), "%s", w_it->valuestring);
        s_weather_seq++;
    }
    unlock();
}

static void handle_frame(const char *payload, size_t len, void *ctx)
{
    (void)len;
    (void)ctx;

    const int64_t now = now_ms();
    bool was_online;
    lock();
    was_online = s_have_rx && (now - s_last_rx_ms <= USB_HB_TIMEOUT_MS);
    s_have_rx = true;
    s_last_rx_ms = now;
    unlock();
    if (!was_online) {
        ESP_LOGI(TAG, "agent online");
    }

    cJSON *root = cJSON_Parse(payload);
    if (!root) {
        ESP_LOGW(TAG, "invalid JSON frame");
        return;
    }
    const cJSON *type_it = cJSON_GetObjectItemCaseSensitive(root, "type");
    const char *type = (cJSON_IsString(type_it) && type_it->valuestring)
                           ? type_it->valuestring : "";
    if (strcmp(type, "tasks") == 0) {
        handle_tasks(root, payload);
    } else if (strcmp(type, "ping") == 0 || strcmp(type, "hello") == 0) {
        sync_time_from(cJSON_GetObjectItemCaseSensitive(root, "ts"));
        if (strcmp(type, "ping") == 0) {
            char pong[64];
            snprintf(pong, sizeof(pong), "{\"type\":\"pong\",\"ts\":%lld}",
                     (long long)time(NULL));
            send_json(pong);
        }
    } else if (strcmp(type, "notify") == 0) {
        handle_notify(root);
    } else if (strcmp(type, "sys") == 0) {
        handle_sys(root);
    } else if (strcmp(type, "pong") == 0) {
        /* action 留给观察日志，无需处理 */
    } else {
        ESP_LOGD(TAG, "unknown frame type: %s", type);
    }
    cJSON_Delete(root);
}

static void usb_link_task(void *arg)
{
    (void)arg;
    usb_proto_parser_t parser;
    usb_proto_parser_init(&parser, s_frame_buf, USB_FRAME_MAX + 1);

    char ready[128];
    snprintf(ready, sizeof(ready),
             "{\"type\":\"ready\",\"fw\":\"rlcd-terminal-slim\",\"ts\":%lld}",
             (long long)time(NULL));
    send_json(ready);
    ESP_LOGI(TAG, "usb link task ready");

    uint8_t buf[512];
    for (;;) {
        const ssize_t n = read(STDIN_FILENO, buf, sizeof(buf));
        if (n > 0) {
            usb_proto_feed(&parser, buf, (size_t)n, handle_frame, NULL);
        } else {
            vTaskDelay(pdMS_TO_TICKS(10));
        }
    }
}

void usb_link_init(void)
{
#if CONFIG_APP_DEBUG_SERIAL
    /* debug_serial 和协议任务都会读 stdin，调试构建里让前者优先，
     * 方便在 USB 配置下重新用串口导入 WiFi 配置。 */
    ESP_LOGW(TAG, "debug serial enabled, usb link task skipped");
    return;
#endif
    s_mux    = xSemaphoreCreateMutex();
    s_tx_mux = xSemaphoreCreateMutex();
    s_res_queue = xQueueCreate(1, sizeof(fetch_result_t));
    s_frame_buf = heap_caps_malloc(USB_FRAME_MAX + 2,
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!s_frame_buf) {
        s_frame_buf = malloc(USB_FRAME_MAX + 2);
    }
    if (!s_mux || !s_tx_mux || !s_res_queue || !s_frame_buf) {
        ESP_LOGE(TAG, "usb link init failed (memory)");
        return;
    }
    xTaskCreate(usb_link_task, "usblink", USB_LINK_STACK, NULL, USB_LINK_PRIO, NULL);
}

bool usb_link_request(vk_list_t *dst, uint32_t gen)
{
    if (!dst) {
        return false;
    }
    lock();
    if (s_pending) {
        unlock();
        return false;
    }
    s_pending = true;
    s_dst = dst;
    unlock();

    char sub[96];
    snprintf(sub, sizeof(sub),
             "{\"type\":\"sub\",\"gen\":%" PRIu32 "}", gen);
    if (!send_json(sub)) {
        lock();
        s_pending = false;
        s_dst = NULL;
        unlock();
        return false;
    }
    return true;
}

bool usb_link_busy(void)
{
    lock();
    const bool busy = s_pending;
    unlock();
    return busy;
}

bool usb_link_poll_result(fetch_result_t *out)
{
    if (!out || !s_res_queue) {
        return false;
    }
    if (xQueueReceive(s_res_queue, out, 0) != pdTRUE) {
        return false;
    }
    lock();
    s_pending = false;
    s_dst = NULL;
    unlock();
    return true;
}

void usb_link_cancel(void)
{
    lock();
    s_pending = false;
    s_dst = NULL;
    unlock();
    if (s_res_queue) {
        xQueueReset(s_res_queue);
    }
}

bool usb_link_online(void)
{
    lock();
    const bool have = s_have_rx;
    const int64_t last = s_last_rx_ms;
    unlock();
    return have && (now_ms() - last <= USB_HB_TIMEOUT_MS);
}

bool usb_link_poll_weather(char *out, size_t out_len)
{
    bool changed = false;
    lock();
    if (s_weather_seq != s_weather_consumed) {
        if (out && out_len > 0) {
            snprintf(out, out_len, "%s", s_weather);
        }
        s_weather_consumed = s_weather_seq;
        changed = true;
    }
    unlock();
    return changed;
}

bool usb_link_poll_notify(char *out, size_t out_len, int64_t *expires_at)
{
    bool changed = false;
    lock();
    if (s_notify_seq != s_notify_consumed) {
        if (out && out_len > 0) {
            snprintf(out, out_len, "%s", s_notify);
        }
        if (expires_at) {
            *expires_at = s_notify_expires;
        }
        s_notify_consumed = s_notify_seq;
        changed = true;
    }
    unlock();
    return changed;
}
