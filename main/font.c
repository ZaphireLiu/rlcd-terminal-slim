#include <stddef.h>
#include "font.h"
#include "font_cjk16.h"

/* 生成的表结构为 font16_glyph_t，与 font_glyph_t 字段一致 */
_Static_assert(sizeof(font16_glyph_t) == sizeof(font_glyph_t), "glyph struct mismatch");

int utf8_next(const char *s, uint32_t *cp)
{
    const unsigned char *p = (const unsigned char *)s;
    if (!p[0]) {
        *cp = 0;
        return 0;
    }
    if (p[0] < 0x80) {
        *cp = p[0];
        return 1;
    }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x1F) << 6) | (p[1] & 0x3F);
        return 2;
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        *cp = ((uint32_t)(p[0] & 0x0F) << 12) | ((uint32_t)(p[1] & 0x3F) << 6) | (p[2] & 0x3F);
        return 3;
    }
    if ((p[0] & 0xF8) == 0xF0) {
        *cp = '?';
        return 4;
    }
    *cp = '?';
    return 1;
}

const font_glyph_t *font_lookup(uint32_t cp)
{
    int lo = 0;
    int hi = FONT16_COUNT - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        uint32_t c = font16_index[mid].cp;
        if (c == cp) {
            return (const font_glyph_t *)&font16_index[mid];
        }
        if (c < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return NULL;
}
