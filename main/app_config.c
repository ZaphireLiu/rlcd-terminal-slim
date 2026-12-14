/*
 * 配置抽象：业务代码只认 app_config_t，不直接碰 Kconfig / secrets.h / SD。
 *
 * 加载顺序：Kconfig + secrets.h 作为默认值，若 SD 卡根目录有 SETTINGS.INI，
 * 逐字段覆盖（坏字段只丢该字段）。读完立刻卸载 SD。
 */
#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"
#include "esp_log.h"

#include "app_config.h"
#include "sdcard.h"
#include "settings.h"

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef APP_WIFI_SSID
#define APP_WIFI_SSID ""
#endif
#ifndef APP_WIFI_PASSWORD
#define APP_WIFI_PASSWORD ""
#endif
#ifndef APP_VIKUNJA_TOKEN
#define APP_VIKUNJA_TOKEN ""
#endif
#ifndef APP_NTFY_TOKEN
#define APP_NTFY_TOKEN ""
#endif

#define SETTINGS_PATH       SDCARD_MOUNT_POINT "/SETTINGS.INI"
#define SETTINGS_MAX_BYTES  4096

static app_config_t s_cfg;
static bool         s_loaded;

static const char *TAG = "cfg";

/* token 只打印前缀，避免日志泄漏 */
static const char *mask(const char *s, char *buf, size_t len)
{
    if (s && s[0]) {
        snprintf(buf, len, "%.5s****", s);
    } else {
        snprintf(buf, len, "(empty)");
    }
    return buf;
}

static void load_defaults(void)
{
    memset(&s_cfg, 0, sizeof(s_cfg));
    s_cfg.src = CFG_SRC_KCONFIG;

    snprintf(s_cfg.wifi_ssid, sizeof(s_cfg.wifi_ssid), "%s", APP_WIFI_SSID);
    snprintf(s_cfg.wifi_pass, sizeof(s_cfg.wifi_pass), "%s", APP_WIFI_PASSWORD);
    snprintf(s_cfg.vk_url, sizeof(s_cfg.vk_url), "%s", CONFIG_APP_VIKUNJA_URL);
    snprintf(s_cfg.vk_token, sizeof(s_cfg.vk_token), "%s", APP_VIKUNJA_TOKEN);
    const int n = snprintf(s_cfg.vk_filter, sizeof(s_cfg.vk_filter), "%s",
                           CONFIG_APP_VIKUNJA_FILTER);
    if (n < 0 || n >= (int)sizeof(s_cfg.vk_filter)) {
        ESP_LOGW(TAG, "Vikunja filter 过长（%d 字节），已截断到 %d 字节；"
                      "截断后的表达式会语法错误，请缩短",
                 n, (int)sizeof(s_cfg.vk_filter) - 1);
    }
    s_cfg.refresh_s = CONFIG_APP_REFRESH_SECONDS;
    s_cfg.link      = CFG_LINK_WIFI;

    /* ntfy 横幅：SD 配置优先，这里是编译期兜底 */
    snprintf(s_cfg.ntfy_url, sizeof(s_cfg.ntfy_url), "%s", CONFIG_APP_NTFY_URL);
    snprintf(s_cfg.ntfy_topic, sizeof(s_cfg.ntfy_topic), "%s", CONFIG_APP_NTFY_TOPIC);
    snprintf(s_cfg.ntfy_token, sizeof(s_cfg.ntfy_token), "%s", APP_NTFY_TOKEN);
}

static void load_from_sd(void)
{
    static char buf[SETTINGS_MAX_BYTES];
    size_t len = 0;
    settings_stats_t st = { 0 };

    if (sdcard_mount() != ESP_OK) {
        return;
    }

    esp_err_t err = sdcard_read_text(SETTINGS_PATH, buf, sizeof(buf), &len);
    if (err == ESP_OK) {
        settings_apply_text(&s_cfg, buf, len, &st);
        if (st.applied > 0) {
            s_cfg.src = CFG_SRC_SD;
        }
        ESP_LOGI(TAG, "SETTINGS.INI: %d 项生效, %d 项非法, %d 个未知 key",
                 st.applied, st.invalid, st.unknown);
    }
    sdcard_unmount();
}

static void log_summary(void)
{
    char token[16];
    ESP_LOGI(TAG, "source=%s link=%s ssid=%s",
             s_cfg.src == CFG_SRC_SD ? "SD" : "KCONFIG",
             s_cfg.link == CFG_LINK_USB ? "usb" : "wifi", s_cfg.wifi_ssid);
    ESP_LOGI(TAG, "url=%s token=%s refresh=%ds filter='%s'",
             s_cfg.vk_url, mask(s_cfg.vk_token, token, sizeof(token)),
             s_cfg.refresh_s, s_cfg.vk_filter);
    ESP_LOGI(TAG, "projects=%d ntfy_topic=%s", s_cfg.project_count,
             s_cfg.ntfy_topic[0] ? s_cfg.ntfy_topic : "(off)");
}

const app_config_t *app_config_get(void)
{
    if (s_loaded) {
        return &s_cfg;
    }

    load_defaults();
    load_from_sd();
    log_summary();

    s_loaded = true;
    return &s_cfg;
}
