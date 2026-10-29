// 由 tools/genfont.py 自动生成，勿手工修改
// 源字体: DejaVuSans.ttf+DroidSansFallbackFull.ttf  像素高: 16  ASCII+GB2312  字形数: 7500  位图: 323004 字节
#pragma once
#include <stdint.h>

#define FONT16_H       22
#define FONT16_BASELINE 17
#define FONT16_COUNT   7500

typedef struct { uint32_t cp; uint32_t off; uint8_t w; uint8_t adv; } font16_glyph_t;

extern const uint8_t font16_blob[323004];
extern const font16_glyph_t font16_index[7500];
