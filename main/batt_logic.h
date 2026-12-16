#pragma once

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

/** 按电池电压（mV）分档：level 0..4，warning 表示低于 3.40 V */
void batt_logic_classify(int mv, int *level, bool *warning);

/** 电压 EMA 平滑：prev < 0 时直接采用新值，否则按 (prev*3 + mv + 2)/4 */
int batt_logic_ema(int prev_mv, int mv);

#ifdef __cplusplus
}
#endif
