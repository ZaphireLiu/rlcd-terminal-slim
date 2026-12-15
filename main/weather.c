/*
 * 天气信息位：调用 Open-Meteo（免费、无需 key），解析逻辑在 weather_parse.c。
 * 只在 fetch 网络任务里串行调用。
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"

#include "weather.h"
#include "weather_parse.h"

static const char *TAG = "weather";

typedef struct {
    char  *buf;
    size_t len;
    size_t cap;
    bool   overflow;
} w_body_t;

static esp_err_t http_event(esp_http_client_event_t *evt)
{
    w_body_t *b = (w_body_t *)evt->user_data;
    if (evt->event_id == HTTP_EVENT_ON_DATA && evt->data_len > 0) {
        if (b->len + (size_t)evt->data_len >= b->cap) {
            b->overflow = true;
            return ESP_FAIL;
        }
        memcpy(b->buf + b->len, evt->data, evt->data_len);
        b->len += evt->data_len;
        b->buf[b->len] = '\0';
    }
    return ESP_OK;
}

esp_err_t weather_fetch(const app_config_t *cfg, char *out, size_t out_len)
{
    if (!cfg || !out || out_len == 0) {
        return ESP_ERR_INVALID_ARG;
    }
    if (out) {
        out[0] = '\0';
    }

    char url[256];
    const int n = snprintf(url, sizeof(url),
                           "https://api.open-meteo.com/v1/forecast"
                           "?latitude=%.4f&longitude=%.4f"
                           "&daily=weather_code,temperature_2m_max,temperature_2m_min"
                           "&timezone=auto&forecast_days=1",
                           cfg->weather_lat, cfg->weather_lon);
    if (n < 0 || (size_t)n >= sizeof(url)) {
        return ESP_ERR_INVALID_SIZE;
    }

    /* 只在一个网络任务里使用，放静态区避免占用 TLS 任务栈 */
    static char resp[8192];
    resp[0] = '\0';
    w_body_t body = { .buf = resp, .len = 0, .cap = sizeof(resp), .overflow = false };
    esp_http_client_config_t hc = {
        .url               = url,
        .method            = HTTP_METHOD_GET,
        .timeout_ms        = 15000,
        .event_handler     = http_event,
        .user_data         = &body,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size       = 2048,
        .buffer_size_tx    = 512,
    };
    esp_http_client_handle_t client = esp_http_client_init(&hc);
    if (!client) {
        ESP_LOGW(TAG, "http init failed");
        return ESP_FAIL;
    }
    esp_http_client_set_header(client, "Accept", "application/json");

    const esp_err_t err = esp_http_client_perform(client);
    const int status = esp_http_client_get_status_code(client);
    esp_http_client_cleanup(client);

    if (err != ESP_OK || status != 200) {
        ESP_LOGW(TAG, "fetch failed: HTTP %d%s (%s)", status,
                 body.overflow ? " body too large" : "", esp_err_to_name(err));
        return (err != ESP_OK) ? err : ESP_ERR_INVALID_RESPONSE;
    }
    if (weather_parse(resp, out, out_len) != 0) {
        ESP_LOGW(TAG, "parse failed");
        return ESP_ERR_INVALID_RESPONSE;
    }
    return ESP_OK;
}
