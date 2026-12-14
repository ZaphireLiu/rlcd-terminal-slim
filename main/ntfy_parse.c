/*
 * ntfy NDJSON 的流式扫描与选择（纯 C + cJSON，可在主机上直接测）。
 *
 * 规则（2026-12-14 定稿）：
 * - 只处理 event == "message"；
 * - body 是 JSON 且 version==1：ttl 必填且 0<ttl<=86400，msg 非空才显示；
 * - 其余情况走 fallback：priority=3，过期=time+450，文本取 title，否则非 JSON body；
 * - 失效（time+ttl < now）的剔除；
 * - 选择：priority 降序 → time 降序 → 先读到者优先。
 */
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cJSON.h"

#include "ntfy_parse.h"

#define FALLBACK_TTL_S 450
#define TTL_MAX_S      86400

/* 按 UTF-8 边界截断，并把 CR/LF 压成空格 */
static void copy_text(char *dst, size_t cap, const char *src, size_t len)
{
    size_t o = 0;
    for (size_t i = 0; i < len && o + 1 < cap; i++) {
        char c = src[i];
        if (c == '\r' || c == '\n') {
            c = ' ';
        }
        dst[o++] = c;
    }
    dst[o] = '\0';

    size_t cut = o;
    size_t start = cut;
    while (start > 0 && ((unsigned char)dst[start - 1] & 0xC0) == 0x80) {
        start--;
    }
    if (start > 0) {
        const unsigned char lead = (unsigned char)dst[start - 1];
        size_t need = 1;
        if ((lead & 0xE0) == 0xC0) {
            need = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            need = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            need = 4;
        }
        if (cut - (start - 1) < need) {
            cut = start - 1;
        }
    } else if (cut > 0) {
        cut = 0;
    }
    dst[cut] = '\0';
}

static bool is_blank(const char *s)
{
    while (*s) {
        if (!isspace((unsigned char)*s)) {
            return false;
        }
        s++;
    }
    return true;
}

static const char *trim_left(const char *s)
{
    while (*s && isspace((unsigned char)*s)) {
        s++;
    }
    return s;
}

/* 返回 true 表示这条消息被纳入了候选比较 */
static bool consider_line(ntfy_scan_t *s, char *line, size_t len)
{
    while (len > 0 && line[len - 1] == '\r') {
        line[--len] = '\0';
    }
    if (len == 0) {
        return false;
    }
    s->scanned++;

    cJSON *ev = cJSON_Parse(line);
    if (!ev) {
        s->rejected++;
        return false;
    }

    const cJSON *event = cJSON_GetObjectItemCaseSensitive(ev, "event");
    if (!cJSON_IsString(event) || !event->valuestring ||
        strcmp(event->valuestring, "message") != 0) {
        cJSON_Delete(ev);
        return false;
    }

    const cJSON *time_it  = cJSON_GetObjectItemCaseSensitive(ev, "time");
    const cJSON *title_it = cJSON_GetObjectItemCaseSensitive(ev, "title");
    const cJSON *msg_it   = cJSON_GetObjectItemCaseSensitive(ev, "message");
    const cJSON *prio_it  = cJSON_GetObjectItemCaseSensitive(ev, "priority");

    /* priority 来自 ntfy 顶层字段（发布时的 X-Priority），不是 body 元数据 */
    int  ev_prio = 3;
    bool prio_ok = true;
    if (prio_it) {
        if (!cJSON_IsNumber(prio_it)) {
            prio_ok = false;
        } else {
            long p = (long)prio_it->valuedouble;
            if (p < 1) p = 1;
            if (p > 5) p = 5;
            ev_prio = (int)p;
        }
    }
    if (!cJSON_IsNumber(time_it) || time_it->valuedouble <= 0) {
        s->rejected++;
        cJSON_Delete(ev);
        return false;
    }
    const time_t msg_time = (time_t)time_it->valuedouble;

    const char *title = (cJSON_IsString(title_it) && title_it->valuestring)
                            ? title_it->valuestring : NULL;
    const char *body  = (cJSON_IsString(msg_it) && msg_it->valuestring)
                            ? msg_it->valuestring : NULL;

    /* 先把 body 当作可能的元数据 JSON 解析 */
    cJSON *meta = NULL;
    const char *body_trim = body ? trim_left(body) : NULL;
    const bool body_is_json = body_trim && body_trim[0] == '{' &&
                              (meta = cJSON_Parse(body_trim)) != NULL;

    bool     use_meta = false;
    int      priority = 3;
    time_t   expire   = 0;
    char     text[sizeof(s->best.text)] = "";

    if (body_is_json && cJSON_IsObject(meta)) {
        const cJSON *ver = cJSON_GetObjectItemCaseSensitive(meta, "version");
        const bool version_ok = cJSON_IsNumber(ver) && ver->valuedouble == 1.0;

        if (version_ok) {
            const cJSON *ttl = cJSON_GetObjectItemCaseSensitive(meta, "ttl");
            const cJSON *msg = cJSON_GetObjectItemCaseSensitive(meta, "msg");

            if (!ttl) {
                /* ttl 缺失：不显示 */
                s->rejected++;
                cJSON_Delete(meta);
                cJSON_Delete(ev);
                return false;
            }
            if (!cJSON_IsNumber(ttl)) {
                /* 类型错误 → fallback */
            } else {
                const double raw = ttl->valuedouble;
                const long ttl_s = (long)raw;
                if (raw <= 0 || ttl_s <= 0 || ttl_s > TTL_MAX_S) {
                    /* ttl 数值非法：拒绝显示 */
                    s->rejected++;
                    cJSON_Delete(meta);
                    cJSON_Delete(ev);
                    return false;
                }
                if (!cJSON_IsString(msg) || !msg->valuestring || !msg->valuestring[0]) {
                    if (title && title[0]) {
                        /* msg 缺失但 title 有值 → fallback */
                    } else {
                        s->rejected++;
                        cJSON_Delete(meta);
                        cJSON_Delete(ev);
                        return false;
                    }
                } else {
                    use_meta = true;
                    expire   = msg_time + ttl_s;
                    copy_text(text, sizeof(text), msg->valuestring,
                              strlen(msg->valuestring));

                    if (!prio_ok) {
                        use_meta = false;   /* priority 类型错误 → fallback */
                    } else {
                        priority = ev_prio;
                    }
                }
            }
        }
    }
    if (meta) {
        cJSON_Delete(meta);
    }

    if (!use_meta) {
        priority = 3;
        expire   = msg_time + FALLBACK_TTL_S;

        if (title && title[0]) {
            copy_text(text, sizeof(text), title, strlen(title));
        } else if (body && !body_is_json) {
            copy_text(text, sizeof(text), body, strlen(body));
        } else {
            /* 无可用文本（或 body 是 JSON 元数据但不可用）→ 跳过 */
            s->rejected++;
            cJSON_Delete(ev);
            return false;
        }
    }
    cJSON_Delete(ev);

    if (is_blank(text)) {
        s->rejected++;
        return false;
    }
    if (expire < s->now) {
        s->expired++;
        return false;
    }

    ntfy_candidate_t *best = &s->best;
    const bool better = !best->has || priority > best->priority ||
                        (priority == best->priority && msg_time > best->time);
    if (better) {
        best->has      = true;
        best->priority = priority;
        best->time     = msg_time;
        memcpy(best->text, text, sizeof(best->text));
    }
    return true;
}

void ntfy_scan_init(ntfy_scan_t *s, time_t now)
{
    if (!s) {
        return;
    }
    memset(s, 0, sizeof(*s));
    s->now = now;
}

void ntfy_scan_flush(ntfy_scan_t *s)
{
    if (!s || s->line_len == 0 || s->line_overflow) {
        s->line_len = 0;
        s->line_overflow = false;
        return;
    }
    s->line[s->line_len] = '\0';
    consider_line(s, s->line, s->line_len);
    s->line_len = 0;
}

void ntfy_scan_feed(ntfy_scan_t *s, const char *data, size_t len)
{
    if (!s || !data) {
        return;
    }
    for (size_t i = 0; i < len; i++) {
        const char c = data[i];
        if (c == '\n') {
            if (!s->line_overflow) {
                s->line[s->line_len] = '\0';
                consider_line(s, s->line, s->line_len);
            }
            s->line_len = 0;
            s->line_overflow = false;
        } else if (s->line_len + 1 < sizeof(s->line)) {
            s->line[s->line_len++] = c;
        } else {
            s->line_overflow = true;
        }
    }
}
