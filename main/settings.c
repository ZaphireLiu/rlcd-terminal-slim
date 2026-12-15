/*
 * SETTINGS.INI 的字段映射与校验（纯 C，可在主机上直接测）。
 *
 * 只做「文本 → app_config_t」这一段：不读文件、不打印日志。
 * 字段规则见 docs/sd-config-plan.md 第 3 节。
 */
#include <ctype.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "ini.h"
#include "settings.h"

/* 截取 src[0..len) 写进 dst，按 UTF-8 字符边界截断，避免半个汉字 */
static void copy_span_utf8(char *dst, size_t dst_len, const char *src, size_t len)
{
    size_t n = len;
    if (n >= dst_len) {
        n = dst_len - 1;
        while (n > 0 && ((unsigned char)src[n] & 0xC0) == 0x80) {
            n--;
        }
    }
    memcpy(dst, src, n);
    dst[n] = '\0';
}

static void copy_utf8(char *dst, size_t dst_len, const char *src)
{
    copy_span_utf8(dst, dst_len, src, strlen(src));
}

static bool parse_int(const char *s, long min, long max, int *out)
{
    if (!*s) {
        return false;
    }
    char *end = NULL;
    const long v = strtol(s, &end, 10);
    if (!end || *end != '\0' || v < min || v > max) {
        return false;
    }
    *out = (int)v;
    return true;
}

static bool parse_float(const char *s, float min, float max, float *out)
{
    if (!*s) {
        return false;
    }
    char *end = NULL;
    const double v = strtod(s, &end);
    if (!end || *end != '\0' || v != v || v < min || v > max) {
        return false;
    }
    *out = (float)v;
    return true;
}

static bool parse_id(const char *begin, const char *end, uint32_t *out)
{
    while (begin < end && (begin[0] == ' ' || begin[0] == '\t')) {
        begin++;
    }
    while (end > begin && (end[-1] == ' ' || end[-1] == '\t')) {
        end--;
    }
    if (begin == end) {
        return false;
    }
    uint64_t v = 0;
    for (const char *p = begin; p < end; p++) {
        if (!isdigit((unsigned char)*p)) {
            return false;
        }
        v = v * 10 + (uint64_t)(*p - '0');
        if (v > 0xFFFFFFFFu) {
            return false;
        }
    }
    /* 0 表示所有项目（不做 project_id 过滤） */
    *out = (uint32_t)v;
    return true;
}

/* 解析 ID 列表 "3+10+11"；0 只能单独出现。成功返回 true。 */
static bool parse_id_list(const char *begin, const char *end, cfg_project_t *proj)
{
    proj->id_count = 0;
    const char *p = begin;
    while (p < end) {
        const char *plus = memchr(p, '+', (size_t)(end - p));
        const char *seg_end = plus ? plus : end;
        uint32_t id = 0;
        if (!parse_id(p, seg_end, &id)) {
            return false;
        }
        if (id == 0) {
            if (begin != p || seg_end != end) {
                return false;   /* 0 不能和其他 ID 混排 */
            }
            proj->id_count = 0;
            return true;
        }
        if (proj->id_count >= CFG_PROJECT_MAX_IDS) {
            return false;
        }
        for (int i = 0; i < proj->id_count; i++) {
            if (proj->ids[i] == id) {
                return false;
            }
        }
        proj->ids[proj->id_count++] = id;
        if (!plus) {
            break;
        }
        p = plus + 1;
    }
    return proj->id_count > 0;
}

/* "42:工作, 87:生活, 3+10+11:游戏"；非法项跳过。返回非法项个数。 */
static int parse_projects(app_config_t *cfg, const char *value)
{
    int bad = 0;
    cfg->project_count = 0;

    const char *p = value;
    while (*p) {
        const char *comma = strchr(p, ',');
        const char *end   = comma ? comma : p + strlen(p);

        const char *colon = memchr(p, ':', (size_t)(end - p));
        if (!colon) {
            bad++;
        } else {
            const char *name_begin = colon + 1;
            const char *name_end   = end;
            while (name_begin < name_end &&
                   (name_begin[0] == ' ' || name_begin[0] == '\t')) {
                name_begin++;
            }
            while (name_end > name_begin &&
                   (name_end[-1] == ' ' || name_end[-1] == '\t')) {
                name_end--;
            }

            cfg_project_t parsed;
            memset(&parsed, 0, sizeof(parsed));
            if (!parse_id_list(p, colon, &parsed) || name_begin == name_end) {
                bad++;
            } else if (cfg->project_count < (int)(sizeof(cfg->projects) /
                                                  sizeof(cfg->projects[0]))) {
                cfg_project_t *proj = &cfg->projects[cfg->project_count];
                *proj = parsed;
                copy_span_utf8(proj->name, sizeof(proj->name), name_begin,
                               (size_t)(name_end - name_begin));
                cfg->project_count++;
            } else {
                bad++;      /* 超过 8 项 */
            }
        }

        if (!comma) {
            break;
        }
        p = comma + 1;
    }

    return bad;
}

settings_result_t settings_apply_kv(app_config_t *cfg, const char *key,
                                    const char *value)
{
    if (!cfg || !key || !value) {
        return SETTINGS_INVALID;
    }

    if (strcmp(key, "link") == 0) {
        if (strcmp(value, "wifi") == 0) {
            cfg->link = CFG_LINK_WIFI;
            return SETTINGS_OK;
        }
        if (strcmp(value, "usb") == 0) {
            cfg->link = CFG_LINK_USB;
            return SETTINGS_OK;
        }
        cfg->link = CFG_LINK_WIFI;
        return SETTINGS_INVALID;
    }
    if (strcmp(key, "wifi_ssid") == 0) {
        copy_utf8(cfg->wifi_ssid, sizeof(cfg->wifi_ssid), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "wifi_pass") == 0) {
        copy_utf8(cfg->wifi_pass, sizeof(cfg->wifi_pass), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "vk_url") == 0) {
        copy_utf8(cfg->vk_url, sizeof(cfg->vk_url), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "vk_token") == 0) {
        copy_utf8(cfg->vk_token, sizeof(cfg->vk_token), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "vk_filter") == 0) {
        copy_utf8(cfg->vk_filter, sizeof(cfg->vk_filter), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "refresh_s") == 0) {
        int v = 0;
        if (parse_int(value, 30, 3600, &v)) {
            cfg->refresh_s = v;
            return SETTINGS_OK;
        }
        cfg->refresh_s = 600;       /* 越界回退默认值 */
        return SETTINGS_INVALID;
    }
    if (strcmp(key, "projects") == 0) {
        return parse_projects(cfg, value) ? SETTINGS_INVALID : SETTINGS_OK;
    }
    if (strcmp(key, "ntfy_url") == 0) {
        copy_utf8(cfg->ntfy_url, sizeof(cfg->ntfy_url), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "ntfy_topic") == 0) {
        copy_utf8(cfg->ntfy_topic, sizeof(cfg->ntfy_topic), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "ntfy_token") == 0) {
        copy_utf8(cfg->ntfy_token, sizeof(cfg->ntfy_token), value);
        return SETTINGS_OK;
    }
    if (strcmp(key, "info_box") == 0) {
        int v = 0;
        if (parse_int(value, 0, 2, &v)) {
            cfg->info_box = v;
            return SETTINGS_OK;
        }
        cfg->info_box = 0;
        return SETTINGS_INVALID;
    }
    if (strcmp(key, "weather_lat") == 0) {
        float v = 0;
        if (parse_float(value, -90.0f, 90.0f, &v)) {
            cfg->weather_lat = v;
            return SETTINGS_OK;
        }
        cfg->weather_lat = 0;
        return SETTINGS_INVALID;
    }
    if (strcmp(key, "weather_lon") == 0) {
        float v = 0;
        if (parse_float(value, -180.0f, 180.0f, &v)) {
            cfg->weather_lon = v;
            return SETTINGS_OK;
        }
        cfg->weather_lon = 0;
        return SETTINGS_INVALID;
    }

    return SETTINGS_UNKNOWN;
}

typedef struct {
    app_config_t    *cfg;
    settings_stats_t *stats;
} apply_ctx_t;

static bool apply_line(const char *key, const char *value, void *ctx)
{
    apply_ctx_t *c = (apply_ctx_t *)ctx;
    switch (settings_apply_kv(c->cfg, key, value)) {
    case SETTINGS_OK:
        c->stats->applied++;
        break;
    case SETTINGS_UNKNOWN:
        c->stats->unknown++;
        break;
    case SETTINGS_INVALID:
        c->stats->invalid++;
        break;
    }
    return true;
}

void settings_apply_text(app_config_t *cfg, const char *text, size_t len,
                         settings_stats_t *stats)
{
    settings_stats_t local = { 0 };
    apply_ctx_t ctx = { .cfg = cfg, .stats = &local };

    if (!cfg || !text) {
        if (stats) {
            *stats = local;
        }
        return;
    }

    ini_parse(text, len, apply_line, &ctx, NULL);
    if (stats) {
        *stats = local;
    }
}
