#pragma once

#include <stdbool.h>
#include <stddef.h>

#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    SETTINGS_OK = 0,     /* 已应用 */
    SETTINGS_UNKNOWN,    /* 未知 key（多半是拼错），忽略 */
    SETTINGS_INVALID,    /* key 认识但值非法；已按字段规则回退 */
} settings_result_t;

typedef struct {
    int applied;
    int unknown;
    int invalid;
} settings_stats_t;

/**
 * 把一对 key/value 写进 cfg（key 由 ini_parse 统一转小写）。
 * 不打印日志，调用方根据返回值决定 WARN。
 */
settings_result_t settings_apply_kv(app_config_t *cfg, const char *key,
                                    const char *value);

/**
 * 解析整份 INI 文本并按字段写入 cfg。逐行独立成败，不会整体放弃。
 * cfg 应先用默认值初始化（app_config_get 的加载流程负责）。
 */
void settings_apply_text(app_config_t *cfg, const char *text, size_t len,
                         settings_stats_t *stats);

#ifdef __cplusplus
}
#endif
