#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CFG_SRC_KCONFIG = 0,   /* 默认：Kconfig + main/secrets.h */
    CFG_SRC_SD,            /* SD 卡上的 SETTINGS.INI */
} cfg_src_t;

typedef enum {
    CFG_LINK_WIFI = 0,     /* 板子自己连网 */
    CFG_LINK_USB,          /* 由 PC agent 通过 USB 供数（T1.5） */
} cfg_link_t;

typedef struct {
    uint32_t id;
    char     name[24];     /* UTF-8，建议 ≤6 汉字 */
} cfg_project_t;

typedef struct {
    cfg_src_t     src;
    cfg_link_t    link;

    char          wifi_ssid[33];
    char          wifi_pass[65];

    char          vk_url[128];
    char          vk_token[96];
    char          vk_filter[128];
    int           refresh_s;

    cfg_project_t projects[8];
    int           project_count;   /* 0 = 不做项目过滤 */

    char          ntfy_url[128];
    char          ntfy_topic[64];
    char          ntfy_token[96];

    /* M2 信息框：当前只解析保存，不参与渲染 */
    int           info_box;
    float         weather_lat;
    float         weather_lon;
} app_config_t;

/**
 * 取得全局配置（第一次调用时加载，之后只读）。
 * 当前只有 Kconfig 来源；M1a 起会在加载前用 SD 卡内容覆盖。
 */
const app_config_t *app_config_get(void);

#ifdef __cplusplus
}
#endif
