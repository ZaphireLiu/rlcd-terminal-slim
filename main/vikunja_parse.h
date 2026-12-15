#pragma once

#include <stddef.h>
#include <time.h>

#include "vikunja.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 解析 "2026-10-29T23:30:00+08:00" / "...Z"，返回 UTC epoch 秒；失败返回 0 */
time_t vk_parse_iso8601(const char *s);

/** 把 filter 表达式编码进 URL；保证以 '\0' 结尾，超长时截断 */
void vk_url_encode(const char *s, char *out, size_t out_len);

/**
 * 解析一页任务响应。
 * 兼容 v2 分页信封 {"items":[...],"total":T,"total_pages":N} 与 v1 裸数组；
 * v2 的 total 写入 list->total，v1 不修改它。
 * @param total_pages 可为 NULL；v1 响应不修改它
 * @return 本页任务条数（含因无日期被跳过的），JSON 非法返回 -1
 */
int vk_parse_page(vk_list_t *list, const char *json, int *total_pages);

#ifdef __cplusplus
}
#endif
