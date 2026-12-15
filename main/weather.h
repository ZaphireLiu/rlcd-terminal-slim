#pragma once

#include <stddef.h>

#include "esp_err.h"

#include "app_config.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * 拉取 Open-Meteo 当日天气并生成 "多云 23°/15°" 文案。
 * 只应在网络任务里调用；成功返回 ESP_OK。
 */
esp_err_t weather_fetch(const app_config_t *cfg, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
