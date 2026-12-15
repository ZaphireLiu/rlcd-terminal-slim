/*
 * Open-Meteo 响应解析（纯 C + cJSON，可在主机上直接测）。
 */
#include <math.h>
#include <stdio.h>

#include "cJSON.h"

#include "weather_parse.h"

const char *weather_condition_name(int code)
{
    switch (code) {
    case 0:  return "晴";
    case 1:  return "少云";
    case 2:  return "多云";
    case 3:  return "阴";
    case 45:
    case 48: return "雾";
    case 51:
    case 53:
    case 55:
    case 61:
    case 80: return "小雨";
    case 56:
    case 57:
    case 66:
    case 67: return "冻雨";
    case 63: return "中雨";
    case 65: return "大雨";
    case 71:
    case 73:
    case 85: return "小雪";
    case 75: return "大雪";
    case 77: return "雪";
    case 81: return "阵雨";
    case 82: return "暴雨";
    case 86: return "阵雪";
    case 95:
    case 96:
    case 99: return "雷阵雨";
    default: return "未知";
    }
}

int weather_parse(const char *json, char *out, size_t out_len)
{
    if (out && out_len > 0) {
        out[0] = '\0';
    }
    if (!json || !out || out_len == 0) {
        return -1;
    }

    cJSON *root = cJSON_Parse(json);
    if (!root) {
        return -1;
    }
    int rc = -1;
    const cJSON *daily = cJSON_GetObjectItemCaseSensitive(root, "daily");
    if (cJSON_IsObject(daily)) {
        const cJSON *wc = cJSON_GetObjectItemCaseSensitive(daily, "weather_code");
        const cJSON *hi = cJSON_GetObjectItemCaseSensitive(daily, "temperature_2m_max");
        const cJSON *lo = cJSON_GetObjectItemCaseSensitive(daily, "temperature_2m_min");
        if (cJSON_IsArray(wc) && cJSON_IsArray(hi) && cJSON_IsArray(lo)) {
            const cJSON *c = cJSON_GetArrayItem(wc, 0);
            const cJSON *h = cJSON_GetArrayItem(hi, 0);
            const cJSON *l = cJSON_GetArrayItem(lo, 0);
            if (cJSON_IsNumber(c) && cJSON_IsNumber(h) && cJSON_IsNumber(l)) {
                const int hi_v = (int)lround(h->valuedouble);
                const int lo_v = (int)lround(l->valuedouble);
                const int n = snprintf(out, out_len, "%s %d°/%d°",
                                       weather_condition_name(c->valueint), hi_v, lo_v);
                if (n > 0 && (size_t)n < out_len) {
                    rc = 0;
                } else {
                    out[0] = '\0';
                }
            }
        }
    }
    cJSON_Delete(root);
    return rc;
}
