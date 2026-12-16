#pragma once

#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int  errors;
    char msg[384];      /* 逐字段错误摘要，直接回给配网页面 */
} config_json_result_t;

/**
 * 解析配网页提交的整份 JSON 配置。
 * 必填：version(=1)、wifi_ssid、wifi_pass、vk_url、vk_token；
 * 可选：vk_filter、refresh_s、link、projects、ntfy_*、info_box(0/1)、weather_*、
 * battery_always(0/1，默认 1)。info_box=1 时必须同时提供 weather_lat 和 weather_lon。
 * 未知字段、类型错误、长度/范围越界都算错误；失败时不修改 out。
 *
 * @return 0 成功；-1 失败（res->msg 里有原因）
 */
int config_json_parse(const char *json, app_config_t *out,
                      config_json_result_t *res);

#ifdef __cplusplus
}
#endif
