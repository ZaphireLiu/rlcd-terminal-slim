/*
 * 配网模式：SoftAP + 单页 HTTP 配置页。
 * 手机连上后打开 192.168.4.1，粘贴整份 JSON，校验通过后写入 NVS 并重启。
 */
#include <stdio.h>
#include <string.h>

#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_random.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "config_json.h"
#include "config_store.h"
#include "net.h"
#include "provision.h"
#include "ui.h"

static const char *TAG = "prov";

#define BODY_MAX 8192

static const char PAGE[] =
    "<!doctype html><html><head><meta charset=\"utf-8\">"
    "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
    "<title>RLCD 配置</title><style>"
    "body{font-family:sans-serif;margin:16px;max-width:720px}"
    "textarea{width:100%;height:46vh;font-family:monospace;font-size:14px}"
    "button{padding:10px 18px;font-size:16px;margin-top:8px}"
    "pre{white-space:pre-wrap;color:#b00}"
    "</style></head><body>"
    "<h3>RLCD 终端配置</h3>"
    "<p>粘贴完整配置 JSON，保存后设备会自动重启并连接 WiFi。</p>"
    "<textarea id=\"t\" placeholder='{\"version\":1,...}'></textarea><br>"
    "<button onclick=\"save()\">保存并重启</button>"
    "<pre id=\"o\"></pre>"
    "<script>"
    "async function save(){"
    "let r=await fetch('/save',{method:'POST',body:document.getElementById('t').value});"
    "let s=await r.text();document.getElementById('o').textContent=s;"
    "if(r.ok){document.getElementById('o').style.color='#070';}"
    "}"
    "</script></body></html>";

static esp_err_t root_get(httpd_req_t *req)
{
    httpd_resp_set_type(req, "text/html; charset=utf-8");
    return httpd_resp_send(req, PAGE, HTTPD_RESP_USE_STRLEN);
}

static esp_err_t save_post(httpd_req_t *req)
{
    if (req->content_len <= 0 || req->content_len > BODY_MAX) {
        httpd_resp_set_status(req, "413 Payload Too Large");
        return httpd_resp_sendstr(req, "配置过大（上限 8 KB）");
    }

    static char body[BODY_MAX + 1];
    int received = 0;
    while (received < req->content_len) {
        const int r = httpd_req_recv(req, body + received, req->content_len - received);
        if (r <= 0) {
            httpd_resp_set_status(req, "400 Bad Request");
            return httpd_resp_sendstr(req, "读取请求失败");
        }
        received += r;
    }
    body[received] = '\0';

    app_config_t cfg;
    config_json_result_t res = { 0 };
    if (config_json_parse(body, &cfg, &res) != 0) {
        ESP_LOGW(TAG, "config rejected: %s", res.msg);
        httpd_resp_set_status(req, "400 Bad Request");
        httpd_resp_set_type(req, "text/plain; charset=utf-8");
        return httpd_resp_sendstr(req, res.msg[0] ? res.msg : "配置无效");
    }

    if (config_store_save(&cfg) != ESP_OK) {
        httpd_resp_set_status(req, "500 Internal Server Error");
        return httpd_resp_sendstr(req, "写入 NVS 失败");
    }

    ESP_LOGI(TAG, "config saved, rebooting");
    httpd_resp_set_type(req, "text/plain; charset=utf-8");
    httpd_resp_sendstr(req, "保存成功，设备正在重启…");
    vTaskDelay(pdMS_TO_TICKS(600));
    esp_restart();
    return ESP_OK;   /* 不会走到 */
}

void provision_run(const app_config_t *cfg)
{
    (void)cfg;

    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
    char ssid[32];
    char pass[9];
    snprintf(ssid, sizeof(ssid), "RLCD-%02X%02X", mac[4], mac[5]);
    for (int i = 0; i < 8; i++) {
        pass[i] = (char)('0' + (esp_random() % 10));
    }
    pass[8] = '\0';

    ui_render_message("配网模式", ssid, pass, "手机连接后打开 192.168.4.1");
    ESP_LOGW(TAG, "AP ssid=%s pass=%s url=http://192.168.4.1", ssid, pass);

    if (net_ap_start(ssid, pass) != ESP_OK) {
        ESP_LOGE(TAG, "AP start failed, rebooting in 5s");
        vTaskDelay(pdMS_TO_TICKS(5000));
        esp_restart();
        return;
    }

    httpd_config_t hc = HTTPD_DEFAULT_CONFIG();
    hc.max_uri_handlers = 4;
    hc.stack_size       = 8192;
    hc.lru_purge_enable = true;

    httpd_handle_t server = NULL;
    if (httpd_start(&server, &hc) != ESP_OK) {
        ESP_LOGE(TAG, "httpd start failed, rebooting in 5s");
        vTaskDelay(pdMS_TO_TICKS(5000));
        esp_restart();
        return;
    }

    const httpd_uri_t root = {
        .uri = "/", .method = HTTP_GET, .handler = root_get, .user_ctx = NULL,
    };
    const httpd_uri_t save = {
        .uri = "/save", .method = HTTP_POST, .handler = save_post, .user_ctx = NULL,
    };
    httpd_register_uri_handler(server, &root);
    httpd_register_uri_handler(server, &save);
    ESP_LOGI(TAG, "http server ready on 192.168.4.1");

    for (;;) {
        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}
