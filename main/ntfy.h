#pragma once

#include <stddef.h>
#include <time.h>

#include "esp_err.h"

#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 从 ntfy 的 NDJSON 响应里取最后一条 event=="message" 的消息。
 * 文案优先用 title；没有 title 就用 message 的第一行。
 *
 * 会就地修改 ndjson（把 '\n' 换成 '\0'）。
 *
 * @param last_time 可为 NULL；找到消息时写入该条的 time（epoch 秒）
 * @return 找到的消息条数（0 表示没有新消息），入参非法返回 -1
 */
int ntfy_parse_latest(char *ndjson, char *out, size_t out_len, time_t *last_time);

/**
 * 拉一次 ntfy 并取最新消息（阻塞，只应在 fetch 任务里调用）。
 * since <= 0 时用 "1h" 作为起点。
 *
 * 成功但频道里没有消息时返回 ESP_OK 且 out 为空串。
 */
esp_err_t ntfy_fetch_latest(const app_config_t *cfg, time_t since,
                            char *out, size_t out_len, time_t *last_time);

#ifdef __cplusplus
}
#endif
