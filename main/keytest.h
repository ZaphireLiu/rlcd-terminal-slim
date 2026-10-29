#pragma once

#ifdef __cplusplus
extern "C" {
#endif

/** 按键测试模式：屏幕实时显示 BOOT/KEY 电平、按住时长、抖动次数，不联网。 */
void keytest_run(void);

#ifdef __cplusplus
}
#endif
