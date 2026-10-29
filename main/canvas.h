#pragma once

#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define CV_W 400
#define CV_H 300
#define CV_ROW_BYTES (CV_W / 8)

/* 1bpp 行优先画布，1 = 白（与 ST7305 玻璃一致） */
void  cv_init(void);
uint8_t *cv_buffer(void);

void cv_clear(bool white);
void cv_pixel(int x, int y, bool white);
void cv_hline(int x, int y, int w, bool white);
void cv_vline(int x, int y, int h, bool white);
void cv_fill_rect(int x, int y, int w, int h, bool white);
void cv_frame(int x, int y, int w, int h, bool white);

/** 画一行文本，y 为字格顶部；max_w>0 时截断并以 … 结尾。返回结束 x 坐标 */
int  cv_text(int x, int y, const char *s, int max_w, bool white);
/** 计算文本像素宽 */
int  cv_text_width(const char *s);
/** 带中划线的文本（用于已完成任务） */
int  cv_text_strike(int x, int y, const char *s, int max_w, bool white);

#ifdef __cplusplus
}
#endif
