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
#include "vikunja_parse.h"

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
    list->total = 0;
    list->capacity = 0;
}

esp_err_t vk_fetch(vk_list_t *list, const char *base, const char *token,
                   const char *filter, char *err, size_t err_len)
{
    /* 最坏情况：vk_filter + done=false + 8 个 ID 的 OR 条件（约 370 字节），
     * 编码后按 3 倍预留 */
    char filter_enc[1280];
    vk_url_encode(filter, filter_enc, sizeof(filter_enc));
    list->count     = 0;
    list->total     = -1;
    list->truncated = false;
    int total_pages = 0;

    for (int page = 1; page <= VK_MAX_PAGES; page++) {
        char url[1536];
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

        int parsed = vk_parse_page(list, body.buf ? body.buf : "[]", &total_pages);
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

    if (list->total < 0) {
        list->total = list->count;   /* v1 裸数组没有 total 字段 */
    }
    qsort(list->items, list->count, sizeof(vk_task_t), cmp_due);
    return ESP_OK;
}

esp_err_t vk_fetch_project_ids(const char *base, const char *token,
                               const char *filter, uint32_t *out, int max,
                               int *out_count, int *total, bool *truncated,
                               char *err, size_t err_len)
{
    if (!base || !token || !filter || !out || max <= 0 || !out_count) {
        return ESP_ERR_INVALID_ARG;
    }
    *out_count = 0;
    if (truncated) {
        *truncated = false;
    }
    if (total) {
        *total = -1;
    }
    char filter_enc[256];
    vk_url_encode(filter, filter_enc, sizeof(filter_enc));
    int total_pages = 0;
    int server_total = -1;
    bool full = false;

    for (int page = 1; page <= VK_MAX_PAGES; page++) {
        char url[512];
        snprintf(url, sizeof(url),
                 "%s/api/v2/tasks?per_page=%d&page=%d&filter=%s",
                 base, VK_PAGE_SIZE, page, filter_enc);
        body_t body = { 0 };
        esp_http_client_config_t cfg = {
            .url               = url,
            .method            = HTTP_METHOD_GET,
            .timeout_ms        = 20000,
            .event_handler     = http_event,
            .user_data         = &body,
            .crt_bundle_attach = esp_crt_bundle_attach,
            .buffer_size       = 4096,
            .buffer_size_tx    = 512,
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
            return (e != ESP_OK) ? e : ESP_ERR_INVALID_RESPONSE;
        }
        cJSON *root = cJSON_Parse(body.buf ? body.buf : "[]");
        free(body.buf);
        if (!root) {
            snprintf(err, err_len, "JSON 解析失败 (page %d)", page);
            return ESP_ERR_INVALID_RESPONSE;
        }
        cJSON *items = root;
        if (cJSON_IsObject(root)) {
            const cJSON *tp = cJSON_GetObjectItemCaseSensitive(root, "total_pages");
            const cJSON *tt = cJSON_GetObjectItemCaseSensitive(root, "total");
            if (cJSON_IsNumber(tp)) {
                total_pages = tp->valueint;
            }
            if (cJSON_IsNumber(tt)) {
                server_total = tt->valueint;
            }
            items = cJSON_GetObjectItemCaseSensitive(root, "items");
        }
        int parsed = 0;
        if (cJSON_IsArray(items)) {
            const cJSON *it = NULL;
            cJSON_ArrayForEach(it, items)
            {
                parsed++;
                const cJSON *pid = cJSON_GetObjectItemCaseSensitive(it, "project_id");
                if (cJSON_IsNumber(pid) && pid->valuedouble > 0 &&
                    pid->valuedouble <= 4294967295.0) {
                    if (*out_count < max) {
                        out[(*out_count)++] = (uint32_t)pid->valuedouble;
                    } else {
                        full = true;
                    }
                }
            }
        }
        cJSON_Delete(root);
        if (total_pages > 0 ? page >= total_pages : parsed < VK_PAGE_SIZE) {
            break;
        }
        if (page == VK_MAX_PAGES) {
            full = true;
        }
    }
    if (total) {
        *total = server_total >= 0 ? server_total : *out_count;
    }
    if (truncated) {
        *truncated = full || (server_total >= 0 && server_total > *out_count);
    }
    return ESP_OK;
}

esp_err_t vk_count(const char *base, const char *token, const char *filter,
                   int *total, char *err, size_t err_len)
{
    if (!base || !token || !filter || !total) {
        return ESP_ERR_INVALID_ARG;
    }
    *total = -1;

    char filter_enc[832];
    vk_url_encode(filter, filter_enc, sizeof(filter_enc));
    char url[1024];
    snprintf(url, sizeof(url),
             "%s/api/v2/tasks?per_page=1&page=1&filter=%s", base, filter_enc);

    body_t body = { 0 };
    esp_http_client_config_t cfg = {
        .url               = url,
        .method            = HTTP_METHOD_GET,
        .timeout_ms        = 20000,
        .event_handler     = http_event,
        .user_data         = &body,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size       = 4096,
        .buffer_size_tx    = 512,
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

    const esp_err_t e = esp_http_client_perform(client);
    const int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (e != ESP_OK || status != 200) {
        snprintf(err, err_len, "HTTP %d%s%s", status,
                 body.overflow ? " (body too large)" : "",
                 e != ESP_OK ? " / request failed" : "");
        free(body.buf);
        return (e != ESP_OK) ? e : ESP_ERR_INVALID_RESPONSE;
    }

    cJSON *root = cJSON_Parse(body.buf ? body.buf : "");
    free(body.buf);
    const cJSON *t = root ? cJSON_GetObjectItemCaseSensitive(root, "total") : NULL;
    if (!cJSON_IsNumber(t)) {
        if (root) {
            cJSON_Delete(root);
        }
        snprintf(err, err_len, "JSON 缺少 total");
        return ESP_ERR_INVALID_RESPONSE;
    }
    *total = t->valueint;
    cJSON_Delete(root);
    return ESP_OK;
}
