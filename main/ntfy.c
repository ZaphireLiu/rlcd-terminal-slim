/*
 * ntfy 横幅：轮询（poll）一次，只取频道里最新的一条消息。
 * 不做订阅、不做弹窗、不建队列——T1 的定位是"角落里看一眼"。
 * 解析在 ntfy_parse.c（主机可测），这里只负责 HTTP。
 */
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include "ntfy.h"

static const char *TAG = "ntfy";

#define NTFY_BODY_MAX (32 * 1024)

typedef struct {
    char  *buf;
    size_t len;
    bool   overflow;
} resp_t;

static esp_err_t http_event(esp_http_client_event_t *evt)
{
    resp_t *r = (resp_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        if (r->len + (size_t)evt->data_len >= NTFY_BODY_MAX) {
            r->overflow = true;
            return ESP_FAIL;
        }
        char *nb = realloc(r->buf, r->len + (size_t)evt->data_len + 1);
        if (!nb) {
            r->overflow = true;
            return ESP_FAIL;
        }
        r->buf = nb;
        memcpy(r->buf + r->len, evt->data, evt->data_len);
        r->len += (size_t)evt->data_len;
        r->buf[r->len] = '\0';
    }
    return ESP_OK;
}

esp_err_t ntfy_fetch_latest(const app_config_t *cfg, time_t since,
                            char *out, size_t out_len, time_t *last_time)
{
    if (!cfg || !cfg->ntfy_url[0] || !cfg->ntfy_topic[0] || !out || out_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    out[0] = '\0';

    char since_str[24];
    if (since > 0) {
        snprintf(since_str, sizeof(since_str), "%lld", (long long)since);
    } else {
        snprintf(since_str, sizeof(since_str), "1h");
    }

    char url[256];
    snprintf(url, sizeof(url), "%s/%s/json?poll=1&since=%s",
             cfg->ntfy_url, cfg->ntfy_topic, since_str);

    resp_t resp = { 0 };
    esp_http_client_config_t hc = {
        .url               = url,
        .method            = HTTP_METHOD_GET,
        .timeout_ms        = 10000,
        .event_handler     = http_event,
        .user_data         = &resp,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size       = 4096,
        .buffer_size_tx    = 512,
    };
    esp_http_client_handle_t client = esp_http_client_init(&hc);
    if (!client) {
        ESP_LOGW(TAG, "http init failed");
        return ESP_FAIL;
    }
    if (cfg->ntfy_token[0]) {
        char auth[128];
        snprintf(auth, sizeof(auth), "Bearer %s", cfg->ntfy_token);
        esp_http_client_set_header(client, "Authorization", auth);
    }
    esp_http_client_set_header(client, "Accept", "application/x-ndjson");

    const esp_err_t err = esp_http_client_perform(client);
    const int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    esp_err_t ret = ESP_OK;
    if (err != ESP_OK || status != 200) {
        ESP_LOGW(TAG, "poll failed: HTTP %d (%s)", status, esp_err_to_name(err));
        ret = (err != ESP_OK) ? err : ESP_ERR_INVALID_RESPONSE;
    } else if (resp.buf) {
        const int n = ntfy_parse_latest(resp.buf, out, out_len, last_time);
        ESP_LOGI(TAG, "poll: %d message(s)%s", n, resp.overflow ? " (truncated)" : "");
        if (n < 0) {
            ret = ESP_ERR_INVALID_RESPONSE;
        }
    }
    free(resp.buf);
    return ret;
}
