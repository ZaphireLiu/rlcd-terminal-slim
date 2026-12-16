#include "batt_logic.h"

/* 电压分档（mV） */
#define BATT_FULL_MV        4100
#define BATT_LEVEL3_MV      3900
#define BATT_LEVEL2_MV      3750
#define BATT_LEVEL1_MV      3600
#define BATT_WARN_MV        3400

void batt_logic_classify(int mv, int *level, bool *warning)
{
    *warning = mv < BATT_WARN_MV;
    if (mv >= BATT_FULL_MV) {
        *level = 4;
    } else if (mv >= BATT_LEVEL3_MV) {
        *level = 3;
    } else if (mv >= BATT_LEVEL2_MV) {
        *level = 2;
    } else if (mv >= BATT_LEVEL1_MV) {
        *level = 1;
    } else {
        *level = 0;
    }
}

int batt_logic_ema(int prev_mv, int mv)
{
    if (prev_mv < 0) {
        return mv;
    }
    return (prev_mv * 3 + mv + 2) / 4;
}
