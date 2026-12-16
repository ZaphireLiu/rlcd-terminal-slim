#include <string.h>
#include "esp_heap_caps.h"
#include "canvas.h"
#include "font.h"

static uint8_t *s_cv;

void cv_init(void)
{
    if (!s_cv) {
        s_cv = heap_caps_malloc(CV_ROW_BYTES * CV_H, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
        if (!s_cv) {
            s_cv = heap_caps_malloc(CV_ROW_BYTES * CV_H, MALLOC_CAP_8BIT);
        }
    }
    cv_clear(true);
}

uint8_t *cv_buffer(void)
{
    return s_cv;
}

void cv_clear(bool white)
{
    memset(s_cv, white ? 0xFF : 0x00, CV_ROW_BYTES * CV_H);
}

void cv_pixel(int x, int y, bool white)
{
    if (x < 0 || y < 0 || x >= CV_W || y >= CV_H) {
        return;
    }
    uint8_t *p = &s_cv[y * CV_ROW_BYTES + (x >> 3)];
    uint8_t  m = (uint8_t)(0x80 >> (x & 7));
    if (white) {
        *p |= m;
    } else {
        *p &= (uint8_t)~m;
    }
}

void cv_hline(int x, int y, int w, bool white)
{
    for (int i = 0; i < w; i++) {
        cv_pixel(x + i, y, white);
    }
}

void cv_vline(int x, int y, int h, bool white)
{
    for (int i = 0; i < h; i++) {
        cv_pixel(x, y + i, white);
    }
}

void cv_fill_rect(int x, int y, int w, int h, bool white)
{
    for (int j = 0; j < h; j++) {
        cv_hline(x, y + j, w, white);
    }
}

void cv_frame(int x, int y, int w, int h, bool white)
{
    cv_hline(x, y, w, white);
    cv_hline(x, y + h - 1, w, white);
    cv_vline(x, y, h, white);
    cv_vline(x + w - 1, y, h, white);
}

static int glyph_draw(int x, int y, const font_glyph_t *g, bool white)
{
    if (!g) {
        return FONT16_H;    /* 缺字用一个空格宽度占位 */
    }
    const uint8_t *bits = font16_blob + g->off;
    const int nb = (g->w + 7) / 8;
    for (int row = 0; row < FONT16_H; row++) {
        const int py = y + row;
        if (py < 0 || py >= CV_H) {
            continue;
        }
        for (int col = 0; col < g->w; col++) {
            const uint8_t byte = bits[row * nb + (col >> 3)];
            if (byte & (1u << (col & 7))) {
                cv_pixel(x + col, py, white);
            }
        }
    }
    return g->adv ? g->adv : g->w;
}

int cv_text_width(const char *s)
{
    int w = 0;
    uint32_t cp;
    while (*s) {
        int n = utf8_next(s, &cp);
        if (!n) {
            break;
        }
        s += n;
        const font_glyph_t *g = font_lookup(cp);
        w += g ? (g->adv ? g->adv : g->w) : FONT16_H;
    }
    return w;
}

int cv_text(int x, int y, const char *s, int max_w, bool white)
{
    const int limit = (max_w > 0) ? x + max_w : 1 << 20;
    const font_glyph_t *ell = font_lookup(0x2026);   /* … */
    const int ell_w = ell ? ell->adv : 0;
    uint32_t cp;
    while (*s) {
        int n = utf8_next(s, &cp);
        if (!n) {
            break;
        }
        const font_glyph_t *g = font_lookup(cp);
        const int adv = g ? (g->adv ? g->adv : g->w) : FONT16_H;
        const bool last = (s[n] == '\0');
        if (x + adv > limit) {
            if (ell && x + ell_w <= limit) {
                glyph_draw(x, y, ell, white);
                return x + ell_w;
            }
            return x;
        }
        /* 后面还有字但放不下“下一个字 + …”时，提前给省略号留位置 */
        if (!last && ell && ell_w && x + adv + ell_w > limit) {
            if (x + ell_w <= limit) {
                glyph_draw(x, y, ell, white);
                return x + ell_w;
            }
            return x;
        }
        glyph_draw(x, y, g, white);
        x += adv;
        s += n;
    }
    return x;
}

int cv_text_strike(int x, int y, const char *s, int max_w, bool white)
{
    const int x0 = x;
    const int x1 = cv_text(x, y, s, max_w, white);
    /* 中划线：比字格中心略高一点 */
    cv_hline(x0, y + FONT16_H / 2 - 1, x1 - x0, white);
    return x1;
}
