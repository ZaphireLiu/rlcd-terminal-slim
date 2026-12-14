#include <string.h>
#include <sys/time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "esp_check.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "esp_sntp.h"
#include "esp_wifi.h"
#include "net.h"

static const char *TAG = "net";

#define BIT_CONNECTED BIT0
#define BIT_FAILED    BIT1

static EventGroupHandle_t s_eg;
static bool               s_wifi_inited;
static bool               s_wifi_started;
static bool               s_sntp_inited;
static bool               s_connected;
static volatile bool      s_reconnect_evt;
static char               s_ip[20] = "0.0.0.0";

static void wifi_event(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        esp_wifi_connect();
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_connected = false;
        xEventGroupClearBits(s_eg, BIT_CONNECTED);
        ESP_LOGW(TAG, "disconnected, retrying");
        esp_wifi_connect();
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));
        s_connected = true;
        s_reconnect_evt = true;
        xEventGroupSetBits(s_eg, BIT_CONNECTED);
        ESP_LOGI(TAG, "got ip %s", s_ip);
    }
}

static esp_err_t wifi_init_once(void)
{
    if (s_wifi_inited) {
        return ESP_OK;
    }
    s_eg = xEventGroupCreate();
    ESP_RETURN_ON_FALSE(s_eg, ESP_ERR_NO_MEM, TAG, "no mem");

    ESP_ERROR_CHECK(esp_netif_init());
    esp_err_t err = esp_event_loop_create_default();
    if (err != ESP_OK && err != ESP_ERR_INVALID_STATE) {
        return err;
    }
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));
    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_STA), TAG, "set sta mode");
    ESP_ERROR_CHECK(esp_event_handler_instance_register(WIFI_EVENT, ESP_EVENT_ANY_ID,
                                                        wifi_event, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(IP_EVENT, IP_EVENT_STA_GOT_IP,
                                                        wifi_event, NULL, NULL));
    s_wifi_inited = true;
    return ESP_OK;
}

esp_err_t net_wifi_connect(const char *ssid, const char *password, int timeout_s)
{
    esp_err_t err = wifi_init_once();
    if (err != ESP_OK) {
        return err;
    }

    wifi_config_t cfg = { 0 };
    strlcpy((char *)cfg.sta.ssid, ssid, sizeof(cfg.sta.ssid));
    strlcpy((char *)cfg.sta.password, password, sizeof(cfg.sta.password));
    cfg.sta.threshold.authmode = WIFI_AUTH_OPEN;

    xEventGroupClearBits(s_eg, BIT_CONNECTED);
    ESP_LOGI(TAG, "connecting to '%s' ...", ssid);
    if (!s_wifi_started) {
        /* 只在第一次设置配置并启动；重试时驱动仍在自动重连，
         * 此时再 esp_wifi_set_config 会返回 "sta is connecting"，
         * 导致重试窗口被跳过（以前 3 次实际只等了 1 次）。 */
        ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_STA, &cfg), TAG, "set sta config");
        ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start sta");  /* STA_START 会自动 connect */
        s_wifi_started = true;
    } else {
        const esp_err_t e = esp_wifi_connect();
        if (e != ESP_OK && e != ESP_ERR_WIFI_CONN && e != ESP_ERR_WIFI_STATE) {
            ESP_LOGW(TAG, "connect retry: %s", esp_err_to_name(e));
        }
    }

    EventBits_t bits = xEventGroupWaitBits(s_eg, BIT_CONNECTED | BIT_FAILED, pdFALSE, pdFALSE,
                                           pdMS_TO_TICKS(timeout_s * 1000));
    if (bits & BIT_CONNECTED) {
        return ESP_OK;
    }
    ESP_LOGE(TAG, "connect timeout");
    return ESP_ERR_TIMEOUT;
}

esp_err_t net_ap_start(const char *ssid, const char *pass)
{
    esp_err_t err = wifi_init_once();
    if (err != ESP_OK) {
        return err;
    }

    esp_netif_create_default_wifi_ap();

    esp_wifi_stop();
    wifi_config_t cfg = { 0 };
    strlcpy((char *)cfg.ap.ssid, ssid, sizeof(cfg.ap.ssid));
    strlcpy((char *)cfg.ap.password, pass, sizeof(cfg.ap.password));
    cfg.ap.ssid_len       = (uint8_t)strlen(ssid);
    cfg.ap.channel        = 1;
    cfg.ap.max_connection = 2;
    cfg.ap.authmode       = WIFI_AUTH_WPA2_PSK;

    ESP_RETURN_ON_ERROR(esp_wifi_set_mode(WIFI_MODE_AP), TAG, "set ap mode");
    ESP_RETURN_ON_ERROR(esp_wifi_set_config(WIFI_IF_AP, &cfg), TAG, "set ap config");
    ESP_RETURN_ON_ERROR(esp_wifi_start(), TAG, "start ap");
    ESP_LOGI(TAG, "softap started: %s", ssid);
    return ESP_OK;
}

bool net_wifi_connected(void)
{
    return s_connected;
}

const char *net_ip_str(void)
{
    return s_ip;
}

bool net_take_reconnect_event(void)
{
    if (s_reconnect_evt) {
        s_reconnect_evt = false;
        return true;
    }
    return false;
}

void net_time_sync_cb(struct timeval *tv)
{
    ESP_LOGI(TAG, "sntp synced");
}

static void sntp_start(void)
{
    if (s_sntp_inited) {
        return;
    }
    esp_sntp_setoperatingmode(SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "ntp.aliyun.com");
    esp_sntp_setservername(1, "cn.pool.ntp.org");
    esp_sntp_setservername(2, "pool.ntp.org");
    sntp_set_time_sync_notification_cb(net_time_sync_cb);
    esp_sntp_init();
    s_sntp_inited = true;
}

void net_time_retry(void)
{
    if (!s_sntp_inited) {
        sntp_start();
        return;
    }
    ESP_LOGW(TAG, "sntp retry");
    esp_sntp_restart();
}

esp_err_t net_time_sync(int timeout_s)
{
    sntp_start();

    for (int i = 0; i < timeout_s * 5; i++) {
        time_t now = 0;
        time(&now);
        if (now > 1700000000) {     /* 2023-11 之后即视为同步成功 */
            ESP_LOGI(TAG, "time ok: %lld", (long long)now);
            return ESP_OK;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return ESP_ERR_TIMEOUT;
}

bool net_time_valid(void)
{
    time_t now = 0;
    time(&now);
    return now > 1700000000;
}
