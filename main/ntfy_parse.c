/*
 * ntfy NDJSON 解析（纯 C + cJSON，可在主机上测）。
 */
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "cJSON.h"

#include "ntfy.h"

/* 按 UTF-8 边界截断 */
static void copy_utf8(char *dst, size_t dst_len, const char *src, size_t src_len)
{
    if (!dst || dst_len == 0) {
        return;
    }
    size_t n = src_len;
    if (n >= dst_len) {
        n = dst_len - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

int ntfy_parse_latest(char *ndjson, char *out, size_t out_len, time_t *last_time)
{
    if (!ndjson || !out || out_len == 0) {
        return -1;
    }
    out[0] = '\0';

    int found = 0;
    char *p = ndjson;
    while (p && *p) {
        char *nl = strchr(p, '\n');
        if (nl) {
            *nl = '\0';
        }
        char *line = p;
        while (*line == '\r') {
            line++;
        }
        size_t line_len = strlen(line);
        while (line_len > 0 && line[line_len - 1] == '\r') {
            line[--line_len] = '\0';
        }

        if (line_len > 0) {
            cJSON *ev = cJSON_Parse(line);
            if (ev) {
                const cJSON *evt = cJSON_GetObjectItemCaseSensitive(ev, "event");
                if (cJSON_IsString(evt) && evt->valuestring &&
                    strcmp(evt->valuestring, "message") == 0) {
                    const cJSON *title = cJSON_GetObjectItemCaseSensitive(ev, "title");
                    const cJSON *msg   = cJSON_GetObjectItemCaseSensitive(ev, "message");
                    const cJSON *tt    = cJSON_GetObjectItemCaseSensitive(ev, "time");

                    const char *text = NULL;
                    size_t text_len = 0;
                    if (cJSON_IsString(title) && title->valuestring && title->valuestring[0]) {
                        text = title->valuestring;
                        text_len = strlen(text);
                    } else if (cJSON_IsString(msg) && msg->valuestring) {
                        text = msg->valuestring;
                        text_len = strcspn(text, "\r\n");   /* 正文只看第一行 */
                    }
                    if (text && text_len > 0) {
                        copy_utf8(out, out_len, text, text_len);
                        if (last_time && cJSON_IsNumber(tt)) {
                            *last_time = (time_t)tt->valuedouble;
                        }
                        found++;
                    }
                }
                cJSON_Delete(ev);
            }
        }

        if (!nl) {
            break;
        }
        p = nl + 1;
    }

    return found;
}
