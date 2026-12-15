#pragma once

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/** "多云 23°/15°" 之类文案的最大长度（含 NUL） */
#define WEATHER_TEXT_LEN 64

/** WMO 天气代码转中文短文案（GB2312 常用字） */
const char *weather_condition_name(int code);

/**
 * 解析 Open-Meteo forecast 响应：
 * daily.weather_code[0] / temperature_2m_max[0] / temperature_2m_min[0]
 * 生成 "多云 23°/15°"。
 * @return 0 成功；-1 非法 JSON、字段缺失或输出缓冲过小
 */
int weather_parse(const char *json, char *out, size_t out_len);

#ifdef __cplusplus
}
#endif
