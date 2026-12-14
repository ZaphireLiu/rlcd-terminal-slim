#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CFG_SRC_KCONFIG = 0,   /* M0.5：Kconfig + main/secrets.h */
    CFG_SRC_SD,            /* M1a：SD 卡上的 SETTINGS.INI */
} cfg_src_t;

typedef struct {
    cfg_src_t src;
    char      wifi_ssid[33];
    char      wifi_pass[65];
    char      vk_url[128];
    char      vk_token[96];
    char      vk_filter[128];
    int       refresh_s;
    bool      hide_done;
} app_config_t;

/**
 * 取得全局配置（第一次调用时加载，之后只读）。
 * M0.5 只有 Kconfig 来源；M1a 再加 SD 卡来源。
 */
const app_config_t *app_config_get(void);

#ifdef __cplusplus
}
#endif
