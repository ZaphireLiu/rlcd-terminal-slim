/*
 * 配网 JSON 的解析与校验（纯 C + cJSON，可在主机上直接测）。
 * 规则：整份替换 + 全量校验；任何错误都不写 NVS。
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "cJSON.h"

#include "config_json.h"

static void fail(config_json_result_t *res, const char *fmt, const char *arg)
{
    if (!res) {
        return;
    }
    res->errors++;
    if (res->msg[0] && strlen(res->msg) + 2 < sizeof(res->msg)) {
        strncat(res->msg, "; ", sizeof(res->msg) - strlen(res->msg) - 1);
    }
    const size_t used = strlen(res->msg);
    if (used + 1 < sizeof(res->msg)) {
        snprintf(res->msg + used, sizeof(res->msg) - used, fmt, arg ? arg : "");
    }
}

static bool copy_str(char *dst, size_t cap, const cJSON *item, const char *name,
                     config_json_result_t *res)
{
    if (!cJSON_IsString(item) || !item->valuestring) {
        fail(res, "%s 必须是字符串", name);
        return false;
    }
    const size_t n = strlen(item->valuestring);
    if (n >= cap) {
        fail(res, "%s 太长（上限 %d 字节）", name);
        return false;
    }
    memcpy(dst, item->valuestring, n + 1);
    return true;
}

static bool copy_required(const cJSON *root, const char *key,
                          char *dst, size_t cap, config_json_result_t *res)
{
    const cJSON *it = cJSON_GetObjectItemCaseSensitive(root, key);
    if (!it) {
        fail(res, "缺少必填字段 %s", key);
        return false;
    }
    if (!copy_str(dst, cap, it, key, res)) {
        return false;
    }
    if (dst[0] == '\0') {
        fail(res, "%s 不能为空", key);
        return false;
    }
    return true;
}

static bool parse_int(const cJSON *it, const char *name, int min, int max,
                      int *out, config_json_result_t *res)
{
    if (!cJSON_IsNumber(it)) {
        fail(res, "%s 必须是数字", name);
        return false;
    }
    const double v = it->valuedouble;
    if (!isfinite(v) || v < min || v > max) {
        fail(res, "%s 超出范围", name);
        return false;
    }
    *out = (int)v;
    return true;
}

static bool parse_projects(const cJSON *arr, app_config_t *cfg,
                           config_json_result_t *res)
{
    if (!cJSON_IsArray(arr)) {
        fail(res, "projects 必须是数组", NULL);
        return false;
    }
    const int n = cJSON_GetArraySize(arr);
    if (n > 8) {
        fail(res, "projects 最多 8 项", NULL);
        return false;
    }
    int count = 0;
    const cJSON *it = NULL;
    cJSON_ArrayForEach(it, arr)
    {
        if (!cJSON_IsObject(it)) {
            fail(res, "projects 每项必须是对象", NULL);
            return false;
        }
        const cJSON *id = cJSON_GetObjectItemCaseSensitive(it, "id");
        const cJSON *nm = cJSON_GetObjectItemCaseSensitive(it, "name");
        cfg_project_t *proj = &cfg->projects[count];
        memset(proj, 0, sizeof(*proj));

        if (cJSON_IsNumber(id)) {
            if (id->valuedouble < 0 || id->valuedouble > 4294967295.0) {
                fail(res, "projects.id 必须是 0 到 4294967295 的整数"
                          "（0 表示所有项目）", NULL);
                return false;
            }
            const uint32_t v = (uint32_t)id->valuedouble;
            if (v == 0) {
                proj->id_count = 0;     /* 所有项目页 */
            } else {
                proj->ids[0]  = v;
                proj->id_count = 1;
            }
        } else if (cJSON_IsArray(id)) {
            const int nids = cJSON_GetArraySize(id);
            if (nids <= 0 || nids > CFG_PROJECT_MAX_IDS) {
                fail(res, "projects.id 数组长度必须是 1 到 8", NULL);
                return false;
            }
            const cJSON *el = NULL;
            int k = 0;
            cJSON_ArrayForEach(el, id)
            {
                if (!cJSON_IsNumber(el) || el->valuedouble <= 0 ||
                    el->valuedouble > 4294967295.0) {
                    fail(res, "projects.id 数组只能包含 1 到 4294967295 的整数",
                         NULL);
                    return false;
                }
                const uint32_t v = (uint32_t)el->valuedouble;
                for (int j = 0; j < k; j++) {
                    if (proj->ids[j] == v) {
                        fail(res, "projects.id 数组不能包含重复 ID", NULL);
                        return false;
                    }
                }
                proj->ids[k++] = v;
            }
            proj->id_count = k;
        } else {
            fail(res, "projects.id 必须是数字或 ID 数组", NULL);
            return false;
        }

        if (!cJSON_IsString(nm) || !nm->valuestring || !nm->valuestring[0]) {
            fail(res, "projects.name 必须是非空字符串", NULL);
            return false;
        }
        const size_t len = strlen(nm->valuestring);
        if (len >= sizeof(cfg->projects[0].name)) {
            fail(res, "projects.name 太长（上限 23 字节）", NULL);
            return false;
        }
        memcpy(proj->name, nm->valuestring, len + 1);
        count++;
    }
    cfg->project_count = count;
    return true;
}

int config_json_parse(const char *json, app_config_t *out,
                      config_json_result_t *res)
{
    if (!json || !out) {
        return -1;
    }
    if (res) {
        res->errors = 0;
        res->msg[0] = '\0';
    }

    cJSON *root = cJSON_Parse(json);
    if (!root || !cJSON_IsObject(root)) {
        fail(res, "不是合法的 JSON 对象", NULL);
        cJSON_Delete(root);
        return -1;
    }

    app_config_t cfg;
    memset(&cfg, 0, sizeof(cfg));
    cfg.src       = CFG_SRC_NVS;
    cfg.link      = CFG_LINK_WIFI;
    cfg.refresh_s = 600;
    cfg.battery_always = 1;
    snprintf(cfg.vk_filter, sizeof(cfg.vk_filter), "%s", "due_date > 1970-01-02");

    const cJSON *version = cJSON_GetObjectItemCaseSensitive(root, "version");
    if (!cJSON_IsNumber(version) || version->valuedouble != 1.0) {
        fail(res, "version 必须是 1", NULL);
    }

    copy_required(root, "wifi_ssid", cfg.wifi_ssid, sizeof(cfg.wifi_ssid), res);
    copy_required(root, "wifi_pass", cfg.wifi_pass, sizeof(cfg.wifi_pass), res);
    copy_required(root, "vk_url", cfg.vk_url, sizeof(cfg.vk_url), res);
    copy_required(root, "vk_token", cfg.vk_token, sizeof(cfg.vk_token), res);

    const cJSON *it = NULL;
    static const char *known[] = {
        "version", "wifi_ssid", "wifi_pass", "vk_url", "vk_token", "vk_filter",
        "refresh_s", "link", "projects", "ntfy_url", "ntfy_topic", "ntfy_token",
        "info_box", "weather_lat", "weather_lon", "battery_always",
    };
    cJSON_ArrayForEach(it, root)
    {
        bool ok = false;
        for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); i++) {
            if (strcmp(it->string, known[i]) == 0) {
                ok = true;
                break;
            }
        }
        if (!ok) {
            fail(res, "未知字段 %s", it->string);
        }
    }

    if ((it = cJSON_GetObjectItemCaseSensitive(root, "vk_filter")) != NULL) {
        copy_str(cfg.vk_filter, sizeof(cfg.vk_filter), it, "vk_filter", res);
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "refresh_s")) != NULL) {
        parse_int(it, "refresh_s", 30, 3600, &cfg.refresh_s, res);
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "link")) != NULL) {
        if (cJSON_IsString(it) && strcmp(it->valuestring, "wifi") == 0) {
            cfg.link = CFG_LINK_WIFI;
        } else if (cJSON_IsString(it) && strcmp(it->valuestring, "usb") == 0) {
            cfg.link = CFG_LINK_USB;
        } else {
            fail(res, "link 只能是 wifi 或 usb", NULL);
        }
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "projects")) != NULL) {
        parse_projects(it, &cfg, res);
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "ntfy_url")) != NULL) {
        copy_str(cfg.ntfy_url, sizeof(cfg.ntfy_url), it, "ntfy_url", res);
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "ntfy_topic")) != NULL) {
        copy_str(cfg.ntfy_topic, sizeof(cfg.ntfy_topic), it, "ntfy_topic", res);
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "ntfy_token")) != NULL) {
        copy_str(cfg.ntfy_token, sizeof(cfg.ntfy_token), it, "ntfy_token", res);
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "info_box")) != NULL) {
        parse_int(it, "info_box", 0, 1, &cfg.info_box, res);
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "battery_always")) != NULL) {
        parse_int(it, "battery_always", 0, 1, &cfg.battery_always, res);
    }
    bool has_lat = false;
    bool has_lon = false;
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "weather_lat")) != NULL) {
        if (!cJSON_IsNumber(it) || it->valuedouble < -90 || it->valuedouble > 90) {
            fail(res, "weather_lat 超出范围", NULL);
        } else {
            cfg.weather_lat = (float)it->valuedouble;
            has_lat = true;
        }
    }
    if ((it = cJSON_GetObjectItemCaseSensitive(root, "weather_lon")) != NULL) {
        if (!cJSON_IsNumber(it) || it->valuedouble < -180 || it->valuedouble > 180) {
            fail(res, "weather_lon 超出范围", NULL);
        } else {
            cfg.weather_lon = (float)it->valuedouble;
            has_lon = true;
        }
    }
    if (has_lat != has_lon) {
        fail(res, "weather_lat 和 weather_lon 必须同时提供", NULL);
    } else if (cfg.info_box == 1 && !(has_lat && has_lon)) {
        fail(res, "info_box=1 需要同时配置 weather_lat 和 weather_lon", NULL);
    }
    cfg.weather_coords_set = has_lat && has_lon;

    cJSON_Delete(root);

    if (res && res->errors > 0) {
        return -1;
    }
    *out = cfg;
    return 0;
}
