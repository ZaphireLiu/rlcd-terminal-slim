/*
 * Vikunja 响应解析：ISO8601、URL 编码、分页信封。
 * 纯 C + cJSON，不依赖 HTTP，可在主机上直接测（tools/hosttest）。
 */
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"

#include "vikunja.h"
#include "vikunja_parse.h"

/* 民用历 -> unix 天，避免依赖 timegm */
static long long days_from_civil(int y, int m, int d)
{
    y -= m <= 2;
    const int      era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (unsigned)((153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1);
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (long long)era * 146097 + (long long)doe - 719468;
}

static bool valid_date(int y, int m, int d)
{
    static const int mdays[] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };
    if (m < 1 || m > 12 || d < 1) {
        return false;
    }
    int max = mdays[m - 1];
    if (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0)) {
        max++;

    }
    return d <= max;
}

time_t vk_parse_iso8601(const char *s)
{
    int Y, M, D, h, m, sec;
    if (!s || sscanf(s, "%d-%d-%dT%d:%d:%d", &Y, &M, &D, &h, &m, &sec) != 6) {
        return 0;
    }
    /* 2026-13-40T99:99:99Z 这类"数字合法但日期不存在"的要拒掉，
     * 否则会被当成有效任务显示在列表里 */
    if (!valid_date(Y, M, D) || h < 0 || h > 23 || m < 0 || m > 59 ||
        sec < 0 || sec > 60) {
        return 0;
    }
    int off_min = 0;
    const char *p = strrchr(s, '+');
    if (!p) {
        p = strrchr(s, '-');
        /* '-' 只在 'T' 之后才可能是时区 */
        if (p && p < strchr(s, 'T')) {
            p = NULL;
        }
    }
    if (p) {
        int oh = 0, om = 0;
        if (sscanf(p + 1, "%d:%d", &oh, &om) >= 1) {
            off_min = (oh * 60 + om) * (p[0] == '-' ? -1 : 1);
        }
    }
    const long long days = days_from_civil(Y, M, D);
    const long long t = days * 86400LL + h * 3600 + m * 60 + sec - off_min * 60;
    return (time_t)t;
}

void vk_url_encode(const char *s, char *out, size_t out_len)
{
    static const char *hex = "0123456789ABCDEF";
    size_t o = 0;
    for (; s && *s && o + 4 < out_len; s++) {
        unsigned char c = (unsigned char)*s;
        if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
            (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~') {
            out[o++] = (char)c;
        } else {
            out[o++] = '%';
            out[o++] = hex[c >> 4];
            out[o++] = hex[c & 0x0F];
        }
    }
    if (out_len > 0) {
        out[o] = '\0';
    }
}

static void copy_utf8(char *dst, size_t dst_len, const char *src)
{
    if (!src) {
        dst[0] = '\0';
        return;
    }
    size_t n = strlen(src);
    if (n >= dst_len) {
        n = dst_len - 1;
        /* 不要把多字节字符截断 */
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

int vk_parse_page(vk_list_t *list, const char *json, int *total_pages)
{
    if (!list || !json) {
        return -1;
    }
    cJSON *root = cJSON_Parse(json);
    if (!root) {
        return -1;
    }

    /*
     * v2 返回分页信封 {"items":[...],"total":N,"total_pages":M}；
     * 兼容 v1 的裸数组形式。
     */
    cJSON *items = root;
    if (cJSON_IsObject(root)) {
        const cJSON *tp = cJSON_GetObjectItemCaseSensitive(root, "total_pages");
        if (total_pages) {
            *total_pages = cJSON_IsNumber(tp) ? tp->valueint : 0;
        }
        const cJSON *tt = cJSON_GetObjectItemCaseSensitive(root, "total");
        if (cJSON_IsNumber(tt)) {
            list->total = tt->valueint;
        }
        items = cJSON_GetObjectItemCaseSensitive(root, "items");
    }
    if (!cJSON_IsArray(items) && !cJSON_IsNull(items) && items != NULL) {
        cJSON_Delete(root);
        return -1;
    }
    int parsed = 0;
    const cJSON *it = NULL;
    cJSON_ArrayForEach(it, items)
    {
        parsed++;
        if (list->count >= list->capacity) {
            list->truncated = true;
            continue;
        }
        const cJSON *due   = cJSON_GetObjectItemCaseSensitive(it, "due_date");
        const cJSON *title = cJSON_GetObjectItemCaseSensitive(it, "title");
        const cJSON *done  = cJSON_GetObjectItemCaseSensitive(it, "done");
        const cJSON *prio  = cJSON_GetObjectItemCaseSensitive(it, "priority");
        const cJSON *pid   = cJSON_GetObjectItemCaseSensitive(it, "project_id");

        if (!cJSON_IsString(due) || !due->valuestring) {
            continue;
        }
        if (strncmp(due->valuestring, "0001-01-01", 10) == 0) {
            continue;   /* Vikunja 的"无日期"占位值 */
        }
        time_t epoch = vk_parse_iso8601(due->valuestring);
        if (epoch <= 0) {
            continue;
        }

        vk_task_t *t = &list->items[list->count++];
        copy_utf8(t->title, sizeof(t->title),
                  cJSON_IsString(title) ? title->valuestring : "");
        t->due_epoch = epoch;
        t->done      = cJSON_IsTrue(done);
        t->priority  = cJSON_IsNumber(prio) ? (uint8_t)prio->valueint : 0;
        t->project_id =
            (cJSON_IsNumber(pid) && pid->valuedouble > 0 &&
             pid->valuedouble <= 4294967295.0)
                ? (uint32_t)pid->valuedouble : 0;

        /* due_date 字符串是用户本地时区，直接取字符即可 */
        memcpy(t->due_md, due->valuestring + 5, 5);   /* MM-DD */
        t->due_md[5] = '\0';
        memcpy(t->due_hm, due->valuestring + 11, 5);  /* HH:MM */
        t->due_hm[5] = '\0';
    }
    cJSON_Delete(root);
    return parsed;
}
