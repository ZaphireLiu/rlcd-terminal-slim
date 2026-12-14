/*
 * 配置抽象：业务代码只认 app_config_t，不直接碰 Kconfig / secrets.h。
 * M0.5 只有一个来源（Kconfig + secrets.h），M1a 加 SD 卡来源后
 * 只需在这里增加分支，上层不用改。
 */
#include <stdio.h>
#include <string.h>

#include "sdkconfig.h"
#include "esp_log.h"

#include "app_config.h"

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

static app_config_t s_cfg;
static bool         s_loaded;

static const char *TAG = "cfg";

const app_config_t *app_config_get(void)
{
    if (s_loaded) {
        return &s_cfg;
    }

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
#ifdef CONFIG_APP_HIDE_DONE
    s_cfg.hide_done = true;
#endif

    s_loaded = true;
    return &s_cfg;
}
