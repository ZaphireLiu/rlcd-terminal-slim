#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "font_cjk16.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    uint32_t cp;      /* Unicode 码点 */
    uint32_t off;     /* 位图在 blob 中的偏移 */
    uint8_t  w;       /* 位图宽（像素） */
    uint8_t  adv;     /* 步进（像素） */
} font_glyph_t;

/** 16px 单色点阵，ASCII + GB2312，查不到返回 NULL */
const font_glyph_t *font_lookup(uint32_t cp);

/** 取一个 UTF-8 字符（返回字节数，非法返回 1，cp 置 0） */
int utf8_next(const char *s, uint32_t *cp);

#ifdef __cplusplus
}
#endif
