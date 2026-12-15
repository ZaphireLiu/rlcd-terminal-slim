#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "app_config.h"
#include "esp_err.h"
#include "vikunja.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    esp_err_t err;
    char      err_msg[96];
    time_t    fetched_at;
    uint32_t  gen;            /* 原样带回请求代际，用于丢弃切换项目前的旧结果 */
    int       undone_total;   /* 全局未完成数（兼容旧字段）；-1 = 未知 */
    int       page_undone[CFG_MAX_PROJECTS]; /* 各配置页未完成数；-1 = 未知 */
    bool      weather_attempted;
    bool      has_weather;
    char      weather[64];    /* 天气文案，如 "多云 23°/15°" */
    bool      has_banner;     /* 本次取到了新的 ntfy 消息 */
    bool      banner_cleared; /* ntfy 拉取成功但已没有有效消息（TTL 过期） */
    char      banner[128];    /* 横幅文案（已截断） */
} fetch_result_t;

/** 启动网络任务（HTTPS 在独立任务里跑，不阻塞 UI/按键） */
void fetch_init(void);

/**
 * 请求一次拉取（非阻塞）。dst 必须已 vk_list_init，且在结果取走前不得访问；
 * 已有请求在跑时返回 false。
 * 拉取全项目任务写入 dst；各配置页的未完成数放在结果的 page_undone 中。
 * @param gen         请求代际，结果中原样返回
 * @param want_weather 本次是否顺带更新天气
 */
bool fetch_request(vk_list_t *dst, uint32_t gen, bool want_weather);

/** 是否有请求在跑或结果未取走 */
bool fetch_busy(void);

/** 取结果（非阻塞）。取到后 fetch_busy() 变回 false。 */
bool fetch_poll_result(fetch_result_t *out);

/** USB 模式下取消在途请求并丢弃未取走结果（WiFi 模式无操作） */
void fetch_cancel_pending(void);

/** USB 模式下 PC agent 是否在线；WiFi 模式恒为 true */
bool fetch_link_online(void);

/** USB 模式下取走异步更新的天气/通知（WiFi 模式返回 false） */
bool fetch_poll_weather(char *out, size_t out_len);
bool fetch_poll_notify(char *out, size_t out_len, int64_t *expires_at);

#ifdef __cplusplus
}
#endif
