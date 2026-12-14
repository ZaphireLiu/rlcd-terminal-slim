/*
 * 极简 INI 解析：逐行扫描，无动态内存，错了只丢当前行。
 * 目标文件是人手改的 SETTINGS.INI（见 docs/sd-config-plan.md）。
 */
#include <ctype.h>
#include <stdbool.h>
#include <string.h>

#include "ini.h"

static bool is_space(char c)
{
    return c == ' ' || c == '\t';
}

static void trim(const char **begin, const char **end)
{
    while (*begin < *end && is_space(**begin)) {
        (*begin)++;
    }
    while (*end > *begin && is_space((*end)[-1])) {
        (*end)--;
    }
}

/* '#' / ';' 在行首或前面是空白时才是注释，避免吃掉密码里的 ';' */
static size_t comment_start(const char *line, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        if ((line[i] == '#' || line[i] == ';') &&
            (i == 0 || is_space(line[i - 1]))) {
            return i;
        }
    }
    return len;
}

int ini_parse(const char *text, size_t len, ini_handler_t fn, void *ctx,
              ini_stats_t *stats)
{
    if (stats) {
        memset(stats, 0, sizeof(*stats));
    }
    if (!text || !fn) {
        return -1;
    }

    size_t pos = 0;
    /* UTF-8 BOM（Windows 记事本） */
    if (len >= 3 && (unsigned char)text[0] == 0xEF &&
        (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) {
        pos = 3;
    }

    char line[INI_LINE_MAX];
    while (pos < len) {
        size_t n = 0;
        bool   too_long = false;

        while (pos < len && text[pos] != '\n') {
            if (n < sizeof(line) - 1) {
                line[n++] = text[pos];
            } else {
                too_long = true;
            }
            pos++;
        }
        if (pos < len) {
            pos++;      /* 吃掉 '\n' */
        }
        line[n] = '\0';

        if (too_long) {
            if (stats) {
                stats->too_long++;
            }
            continue;
        }

        while (n > 0 && line[n - 1] == '\r') {
            line[--n] = '\0';
        }

        n = comment_start(line, n);
        const char *begin = line;
        const char *end   = line + n;
        trim(&begin, &end);
        if (begin == end) {
            continue;   /* 空行 / 纯注释 */
        }

        const char *eq = memchr(begin, '=', (size_t)(end - begin));
        if (!eq) {
            if (stats) {
                stats->no_sep++;
            }
            continue;
        }

        const char *key_begin = begin;
        const char *key_end   = eq;
        const char *val_begin = eq + 1;
        const char *val_end   = end;
        trim(&key_begin, &key_end);
        trim(&val_begin, &val_end);
        if (key_begin == key_end) {
            if (stats) {
                stats->no_sep++;
            }
            continue;
        }

        /* 就地把 key 转小写并截断；value 末尾补 '\0'。
         * 写入位置都在 line[] 内（end 最多指向 line[n]，即 '\0'）。 */
        char *k = (char *)key_begin;
        char *k_end = (char *)key_end;
        for (char *p = k; p < k_end; p++) {
            *p = (char)tolower((unsigned char)*p);
        }
        *k_end = '\0';
        *(char *)val_end = '\0';

        if (stats) {
            stats->parsed++;
        }
        if (!fn(k, val_begin, ctx)) {
            break;
        }
    }

    return 0;
}
