#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "batt_logic.h"

static int g_fail;

static void expect(bool cond, const char *name)
{
    if (!cond) {
        printf("FAIL: %s\n", name);
        g_fail++;
    }
}

static void expect_level(int mv, int level, bool warning, const char *name)
{
    int got_level = -1;
    bool got_warn = false;
    batt_logic_classify(mv, &got_level, &got_warn);
    if (got_level != level || got_warn != warning) {
        printf("FAIL: %s (%d mV -> level=%d warn=%d, want %d/%d)\n",
               name, mv, got_level, (int)got_warn, level, (int)warning);
        g_fail++;
    }
}

int main(void)
{
    expect_level(4150, 4, false, "满电 >=4100");
    expect_level(4100, 4, false, "4 格下边界");
    expect_level(4099, 3, false, "3 格上边界");
    expect_level(3900, 3, false, "3 格下边界");
    expect_level(3899, 2, false, "2 格上边界");
    expect_level(3750, 2, false, "2 格下边界");
    expect_level(3749, 1, false, "1 格上边界");
    expect_level(3600, 1, false, "1 格下边界");
    expect_level(3599, 0, false, "空电、未到警告");
    expect_level(3400, 0, false, "警告上边界");
    expect_level(3399, 0, true, "低电警告");
    expect_level(3000, 0, true, "严重低电");

    expect(batt_logic_ema(-1, 4000) == 4000, "首次采样直接采用");
    expect(batt_logic_ema(4000, 3800) == 3950, "EMA 3:1 下跳");
    expect(batt_logic_ema(3950, 4150) == 4000, "EMA 3:1 上跳");
    expect(batt_logic_ema(4000, 4001) == 4000, "EMA 舍入");
    int v = 4000;
    for (int i = 0; i < 20; i++) {
        v = batt_logic_ema(v, 3600);
    }
    expect(v >= 3600 && v <= 3610, "EMA 收敛到新值");

    if (g_fail) {
        printf("batt_logic_test: %d 项失败\n", g_fail);
        return 1;
    }
    printf("batt_logic_test: 全部通过\n");
    return 0;
}
