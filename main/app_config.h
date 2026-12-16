#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CFG_SRC_KCONFIG = 0,   /* 默认：Kconfig + main/secrets.h */
    CFG_SRC_NVS,           /* 配网写入 NVS 的配置 */
} cfg_src_t;

typedef enum {
    CFG_LINK_WIFI = 0,     /* 板子自己连网 */
    CFG_LINK_USB,          /* 由 PC agent 通过 USB 供数（T1.5） */
} cfg_link_t;

#define CFG_MAX_PROJECTS     8
#define CFG_PROJECT_MAX_IDS  8

typedef struct {
    uint32_t ids[CFG_PROJECT_MAX_IDS];
    int      id_count;     /* 0 = 所有项目页（不做项目过滤） */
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

    /* M2 底栏信息位：0 = 关闭，1 = 显示天气 */
    int           info_box;
    float         weather_lat;
    float         weather_lon;
    bool          weather_coords_set;   /* 配置里显式提供了经纬度（区分真实的 0,0） */

    /* 电池图标显示策略：1 = 一直显示，0 = 仅 1 格/空电/低电时显示 */
    int           battery_always;
} app_config_t;

/** 是否启用底栏天气信息位（info_box=1 且经纬度已配置） */
static inline bool app_config_weather_enabled(const app_config_t *cfg)
{
    return cfg && cfg->info_box == 1 && cfg->weather_coords_set;
}

/**
 * 取得全局配置（第一次调用时加载，之后只读）。
 * 当前只有 Kconfig 来源；M1a 起会在加载前用 SD 卡内容覆盖。
 */
const app_config_t *app_config_get(void);

#ifdef __cplusplus
}
#endif
