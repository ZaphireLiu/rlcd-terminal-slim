#pragma once

#include <stddef.h>
#include <time.h>

#include "esp_err.h"

#include "app_config.h"
#include "ntfy_parse.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 拉取最近 24h 的 ntfy 消息并填充 scan->best（只应在网络任务里调用）。
 * 调用前用 ntfy_scan_init() 设置 now；时钟无效时调用方不应发起请求。
 *
 * 成功但没有可用消息时返回 ESP_OK，scan->best.has 为 false。
 */
esp_err_t ntfy_fetch_latest(const app_config_t *cfg, ntfy_scan_t *scan);

#ifdef __cplusplus
}
#endif
