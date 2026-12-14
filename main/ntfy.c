/*
 * ntfy 横幅：每轮拉最近 24h，流式扫描后只保留一条最优候选。
 * 解析与选择在 ntfy_parse.c（主机可测），这里只负责 HTTP。
 */
#include <stdio.h>
#include <time.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include "ntfy.h"

static const char *TAG = "ntfy";

typedef struct {
    ntfy_scan_t *scan;
    size_t       bytes;
} resp_t;

static esp_err_t http_event(esp_http_client_event_t *evt)
{
    resp_t *r = (resp_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        r->bytes += (size_t)evt->data_len;
        ntfy_scan_feed(r->scan, evt->data, (size_t)evt->data_len);
    }
    return ESP_OK;
}

esp_err_t ntfy_fetch_latest(const app_config_t *cfg, ntfy_scan_t *scan)
{
    if (!cfg || !scan || !cfg->ntfy_url[0] || !cfg->ntfy_topic[0] || scan->now <= 0) {
        return ESP_ERR_INVALID_ARG;
    }

    /* 去掉配置里可能带的结尾斜杠，避免 //topic/json */
    char base[sizeof(cfg->ntfy_url)];
    snprintf(base, sizeof(base), "%s", cfg->ntfy_url);
    size_t n = strlen(base);
    while (n > 0 && base[n - 1] == '/') {
        base[--n] = '\0';
    }

    char url[320];
    snprintf(url, sizeof(url), "%s/%s/json?poll=1&since=24h", base, cfg->ntfy_topic);

    resp_t resp = { .scan = scan, .bytes = 0 };
    esp_http_client_config_t hc = {
        .url               = url,
        .method            = HTTP_METHOD_GET,
        .timeout_ms        = 15000,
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

    ntfy_scan_flush(scan);

    if (err != ESP_OK || status != 200) {
        ESP_LOGW(TAG, "poll failed: HTTP %d (%s)", status, esp_err_to_name(err));
        return (err != ESP_OK) ? err : ESP_ERR_INVALID_RESPONSE;
    }

    ESP_LOGI(TAG, "poll: %u bytes, scanned=%d expired=%d rejected=%d",
             (unsigned)resp.bytes, scan->scanned, scan->expired, scan->rejected);
    if (scan->best.has) {
        ESP_LOGI(TAG, "chosen: priority=%d time=%lld",
                 scan->best.priority, (long long)scan->best.time);
    }
    return ESP_OK;
}
