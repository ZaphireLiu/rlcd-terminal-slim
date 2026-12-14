#pragma once

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 单行上限；更长的行整行跳过并计入 stats->too_long */
#define INI_LINE_MAX 256

/** 每解析出一对 key/value 调用一次；返回 false 中止解析 */
typedef bool (*ini_handler_t)(const char *key, const char *value, void *ctx);

typedef struct {
    int parsed;     /* 成功交给回调的键值对数量 */
    int too_long;   /* 超过 INI_LINE_MAX、被整行跳过的行数 */
    int no_sep;     /* 非空但缺少 '='（或 key 为空）的行数 */
} ini_stats_t;

/**
 * 解析 INI 文本，不修改入参、不分配内存。
 *
 * 规则（与 docs/sd-config-plan.md 一致）：
 * - 跳过 UTF-8 BOM、行尾 \r、空行；
 * - key 两端空白裁掉并转成小写（即 key 大小写不敏感）；
 * - value 两端空白裁掉；
 * - '#' / ';' 位于行首或前面是空白时作为注释起点，
 *   因此 `wifi_pass = a;b` 里的分号会保留；
 * - 没有 '=' 的行不会中止解析，只计入 no_sep；
 * - key 或 value 缓冲由回调自行复制：指针只在下一次回调前有效。
 *
 * @return 0 成功；-1 参数非法
 */
int ini_parse(const char *text, size_t len, ini_handler_t fn, void *ctx,
              ini_stats_t *stats);

#ifdef __cplusplus
}
#endif
