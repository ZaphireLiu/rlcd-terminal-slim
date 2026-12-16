#pragma once

#include <stdbool.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** 初始化电池电压检测（GPIO4 / ADC1_CH3，1/3 分压） */
esp_err_t batt_init(void);

/** 采样一次并更新滤波值；返回显示等级或低电警告是否变化 */
bool batt_update(void);

/** 当前显示等级：-1 未知，0 空电，1..4 格 */
int batt_level(void);

/** 是否低电警告（< 3.40 V） */
bool batt_warning(void);

/** 最近一次滤波后的电池电压（mV），未知返回 -1 */
int batt_voltage_mv(void);

#ifdef __cplusplus
}
#endif
