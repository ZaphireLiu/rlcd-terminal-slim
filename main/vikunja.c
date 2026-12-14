#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "cJSON.h"

#include "vikunja.h"

static const char *TAG = "vikunja";

#define VK_PAGE_SIZE 50
#define VK_MAX_PAGES 6
#define VK_BODY_MAX (1024 * 512)

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   overflow;
} body_t;

static esp_err_t http_event(esp_http_client_event_t *evt)
{
    body_t *b = (body_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        if (b->len + (size_t)evt->data_len > b->cap) {
            size_t ncap = b->cap ? b->cap * 2 : 8192;
            while (ncap <= b->len + (size_t)evt->data_len) {   /* 末尾还要放 '\0' */
                ncap *= 2;
            }
            if (ncap > VK_BODY_MAX) {
                b->overflow = true;
                return ESP_FAIL;
            }
            char *nb = heap_caps_realloc(b->buf, ncap, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
            if (!nb) {
                nb = heap_caps_realloc(b->buf, ncap, MALLOC_CAP_8BIT);
            }
            if (!nb) {
                b->overflow = true;
                return ESP_FAIL;
            }
            b->buf = nb;
            b->cap = ncap;
        }
        memcpy(b->buf + b->len, evt->data, evt->data_len);
        b->len += evt->data_len;
        b->buf[b->len] = '\0';
    }
    return ESP_OK;
}

/* 民用历 -> unix 天，避免依赖 timegm */
static long long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const int      era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (long long)era * 146097 + (long long)doe - 719468;
}

/** 解析 "2026-10-29T23:30:00+08:00" / "...Z"，返回 UTC epoch 秒；失败返回 0 */
static time_t parse_iso8601(const char *s)
{
    int Y, M, D, h, m, sec;
    if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6) {
        return 0;
    }
    int off_min = 0;
    const char *p = strrchr(s, '+');
    if (!p) {
        p = strrchr(s, '-');
        /* '-' 只在 'T' 之后才可能是时区 */
        if (p && p < strchr(s, 'T')) {
            p = NULL;
        }
    }
    if (p) {
        int oh = 0, om = 0;
        if (sscanf(p + 1, "%d:%d", &oh, &om) >= 1) {
            off_min = (oh * 60 + om) * (p[0] == '-' ? -1 : 1);
        }
    }
    const long long days = days_from_civil(Y, M, D);
    const long long t = days * 86400LL + h * 3600 + m * 60 + sec - off_min * 60;
    return (time_t)t;
}

static void url_encode(const char *s, char *out, size_t out_len)
{
    static const char *hex = "0123456789ABCDEF";
    size_t o = 0;
    for (; *s && o + 4 < out_len; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 0x0F];
        }
    }
    out[o] = '\0';
}

static int cmp_due(const void *a, const void *b)
{
    const vk_task_t *ta = (const vk_task_t *)a;
    const vk_task_t *tb = (const vk_task_t *)b;
    if (ta->due_epoch != tb->due_epoch) {
        return (ta->due_epoch < tb->due_epoch) ? -1 : 1;
    }
    return 0;
}

esp_err_t vk_list_init(vk_list_t *list)
{
    memset(list, 0, sizeof(*list));
    list->items = heap_caps_calloc(VK_MAX_TASKS, sizeof(vk_task_t),
                                   MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
    if (!list->items) {
        list->items = heap_caps_calloc(VK_MAX_TASKS, sizeof(vk_task_t), MALLOC_CAP_8BIT);
    }
    if (!list->items) {
        return ESP_ERR_NO_MEM;
    }
    list->capacity = VK_MAX_TASKS;
    return ESP_OK;
}

void vk_list_free(vk_list_t *list)
{
    if (list->items) {
        free(list->items);
        list->items = NULL;
    }
    list->count = 0;
    list->capacity = 0;
}

static void copy_utf8(char *dst, size_t dst_len, const char *src)
{
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_len) {
        n = dst_len - 1;
        /* 不要把多字节字符截断 */
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static int parse_page(vk_list_t *list, const char *json, int *total_pages)
{
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        return -1;
    }

    /*
     * v2 返回分页信封 {"items":[...],"total":N,"total_pages":M}；
     * 兼容 v1 的裸数组形式。
     */
    cJSON *items = root;
    if (cJSON_IsObject(root)) {
        const cJSON *tp = cJSON_GetObjectItemCaseSensitive(root, "total_pages");
        if (total_pages) {
            *total_pages = cJSON_IsNumber(tp) ? tp->valueint : 0;
        }
        items = cJSON_GetObjectItemCaseSensitive(root, "items");
    }
    if (!cJSON_IsArray(items) && !cJSON_IsNull(items) && items != NULL) {
        cJSON_Delete(root);
        return -1;
    }
    int parsed = 0;
    const cJSON *it = NULL;
    cJSON_ArrayForEach(it, items)
    {
        parsed++;
        if (list->count >= list->capacity) {
            list->truncated = true;
            continue;
        }
        const cJSON *due    = cJSON_GetObjectItemCaseSensitive(it, "due_date");
        const cJSON *title  = cJSON_GetObjectItemCaseSensitive(it, "title");
        const cJSON *done   = cJSON_GetObjectItemCaseSensitive(it, "done");
        const cJSON *prio   = cJSON_GetObjectItemCaseSensitive(it, "priority");

        if (!cJSON_IsString(due) || !due->valuestring) {
            continue;
        }
        if (strncmp(due->valuestring, "0001-01-01", 10) == 0) {
            continue;   /* Vikunja 的"无日期"占位值 */
        }
        time_t epoch = parse_iso8601(due->valuestring);
        if (epoch <= 0) {
            continue;
        }

        vk_task_t *t = &list->items[list->count++];
        copy_utf8(t->title, sizeof(t->title),
                  cJSON_IsString(title) ? title->valuestring : "");
        t->due_epoch = epoch;
        t->done      = cJSON_IsTrue(done);
        t->priority  = cJSON_IsNumber(prio) ? (uint8_t)prio->valueint : 0;

        /* due_date 字符串是用户本地时区，直接取字符即可 */
        memcpy(t->due_md, due->valuestring + 5, 5);   /* MM-DD */
        t->due_md[5] = '\0';
        memcpy(t->due_hm, due->valuestring + 11, 5);  /* HH:MM */
        t->due_hm[5] = '\0';
    }
    cJSON_Delete(root);
    return parsed;
}

esp_err_t vk_fetch(vk_list_t *list, const char *base, const char *token,
                   const char *filter, char *err, size_t err_len)
{
    char filter_enc[256];
    url_encode(filter, filter_enc, sizeof(filter_enc));
    list->count     = 0;
    list->truncated = false;
    int total_pages = 0;

    for (int page = 1; page <= VK_MAX_PAGES; page++) {
        char url[512];
        snprintf(url, sizeof(url),
                 "%s/api/v2/tasks?per_page=%d&page=%d&sort_by=due_date&order_by=asc&filter=%s",
                 base, VK_PAGE_SIZE, page, filter_enc);

        body_t body = { 0 };
        esp_http_client_config_t cfg = {
            .url               = url,
            .method            = HTTP_METHOD_GET,
            .timeout_ms        = 20000,
            .event_handler     = http_event,
            .user_data         = &body,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .buffer_size       = 8192,
            .buffer_size_tx    = 1024,
        };
        esp_http_client_handle_t client = esp_http_client_init(&cfg);
        if (!client) {
            snprintf(err, err_len, "http init failed");
            return ESP_FAIL;
        }
        char auth[160];
        snprintf(auth, sizeof(auth), "Bearer %s", token);
        esp_http_client_set_header(client, "Authorization", auth);
        esp_http_client_set_header(client, "Accept", "application/json");

        esp_err_t e = esp_http_client_perform(client);
        int status = esp_http_client_get_status_code(client);
        esp_http_client_cleanup(client);

        if (e != ESP_OK || status != 200) {
            snprintf(err, err_len, "HTTP %d%s%s", status,
                     body.overflow ? " (body too large)" : "",
                     e != ESP_OK ? " / request failed" : "");
            free(body.buf);
            ESP_LOGW(TAG, "fetch page %d failed: %s", page, err);
            return (e != ESP_OK) ? e : ESP_ERR_INVALID_RESPONSE;
        }

        int parsed = parse_page(list, body.buf ? body.buf : "[]", &total_pages);
        free(body.buf);
        if (parsed < 0) {
            snprintf(err, err_len, "JSON 解析失败 (page %d)", page);
            return ESP_ERR_INVALID_RESPONSE;
        }
        ESP_LOGI(TAG, "page %d: %d tasks, kept %d", page, parsed, list->count);

        /* v2 有 total_pages 就按它翻页；v1 裸数组回退到"不满一页即结束" */
        if (total_pages > 0 ? page >= total_pages : parsed < VK_PAGE_SIZE) {
            break;
        }
    }

    qsort(list->items, list->count, sizeof(vk_task_t), cmp_due);
    return ESP_OK;
}
