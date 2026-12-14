#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <time.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    bool   has;
    int    priority;      /* 1–5 */
    time_t time;
    char   text[128];
} ntfy_candidate_t;

typedef struct {
    time_t            now;       /* 判断 TTL 用的当前时间（必须有效） */
    ntfy_candidate_t  best;
    int               scanned;
    int               expired;
    int               rejected;
    /* 内部行缓冲 */
    char              line[8192];
    size_t            line_len;
    bool              line_overflow;
} ntfy_scan_t;

/** 初始化一次 24h 窗口的扫描 */
void ntfy_scan_init(ntfy_scan_t *s, time_t now);

/** 喂入 NDJSON 片段（可跨多次调用），内部按行处理并维护最优候选 */
void ntfy_scan_feed(ntfy_scan_t *s, const char *data, size_t len);

/** 处理末尾没有换行符的最后一行 */
void ntfy_scan_flush(ntfy_scan_t *s);

#ifdef __cplusplus
}
#endif
