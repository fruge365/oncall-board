/*
 * font.c — 中文字模查表与贴图
 *
 * 逻辑沿用 ESP32 版验证过的实现，只把落点从 MSB-first 帧换成本项目的
 * LSB-first 帧（ui_pixel），字模数据本身不变。
 */

#include <stddef.h>

#include "font.h"
#include "font_cn.h"
#include "ui_frame.h"

typedef struct {
    const oncall_glyph_t *table;
    int                   count;
    const uint8_t        *pool;
    int                   px;
} fontset_t;

#define SET(tbl, pool, px) {tbl, (int)(sizeof(tbl) / sizeof(tbl[0])), pool, px}

/*
 * 只有三档字模。48px 不单独生成：它是 24px 的两倍放大。
 * 48px 只用在时间和告警页标题上，2 倍放大的锯齿在 400x300 上看不出来。
 */
static const fontset_t font_sets[4] = {
    SET(font_table_12, font_pool_12, 12),
    SET(font_table_24, font_pool_24, 24),
    SET(font_table_48, font_pool_48, 48),
    SET(font_table_72, font_pool_72, 72),
};

/* 返回实际取用的字模，*scale 是放大倍数 */
static const fontset_t *font_pick(uint8_t font, int *scale)
{
    switch (font) {
    case FONT_L:
        *scale = 2;
        return &font_sets[1];
    case FONT_XL:
        *scale = 1;
        return &font_sets[3];
    case FONT_N:
        *scale = 1;
        return &font_sets[2];
    case FONT_M:
        *scale = 1;
        return &font_sets[1];
    case FONT_S:
    default:
        *scale = 1;
        return &font_sets[0];
    }
}

/* UTF-8 解一个码点，返回消耗的字节数；非法序列按单字节处理 */
static int utf8_next(const unsigned char *s, uint32_t *cp)
{
    if (s[0] < 0x80) {
        *cp = s[0];
        return 1;
    }
    if ((s[0] & 0xE0) == 0xC0 && s[1] != '\0') {
        *cp = ((uint32_t)(s[0] & 0x1F) << 6) | (s[1] & 0x3F);
        return 2;
    }
    if ((s[0] & 0xF0) == 0xE0 && s[1] != '\0' && s[2] != '\0') {
        *cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) | (s[2] & 0x3F);
        return 3;
    }
    if ((s[0] & 0xF8) == 0xF0 && s[1] != '\0' && s[2] != '\0' && s[3] != '\0') {
        *cp = ((uint32_t)(s[0] & 0x07) << 18) | ((uint32_t)(s[1] & 0x3F) << 12) |
              ((uint32_t)(s[2] & 0x3F) << 6) | (s[3] & 0x3F);
        return 4;
    }
    *cp = s[0];
    return 1;
}

static const oncall_glyph_t *glyph_find(const fontset_t *fs, uint32_t cp)
{
    int lo = 0;
    int hi = fs->count - 1;

    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (fs->table[mid].cp == cp) {
            return &fs->table[mid];
        }
        if (fs->table[mid].cp < cp) {
            lo = mid + 1;
        } else {
            hi = mid - 1;
        }
    }
    return NULL;
}

int font_advance(uint32_t codepoint, uint8_t font)
{
    int             scale = 1;
    const fontset_t *fs   = font_pick(font, &scale);
    /* 百分号在字模里按整格存（半格会挤成一道细线），步进必须跟着给整格 */
    int             w     = (codepoint < 0x80 && codepoint != '%') ? fs->px / 2 : fs->px;
    return w * scale;
}

int font_line_height(uint8_t font)
{
    int             scale = 1;
    const fontset_t *fs   = font_pick(font, &scale);
    return fs->px * scale;
}

int font_text_width(const char *text, uint8_t font)
{
    int w = 0;

    if (text == NULL) {
        return 0;
    }

    const unsigned char *p = (const unsigned char *)text;
    while (*p != '\0') {
        uint32_t cp = 0;
        int      n  = utf8_next(p, &cp);
        w += font_advance(cp, font);
        p += n;
    }
    return w;
}

void font_draw(uint8_t *fb, const char *text, int x, int y, uint8_t font, int black)
{
    int              scale = 1;
    const fontset_t *fs    = font_pick(font, &scale);
    int              pen   = x;

    if (text == NULL || fb == NULL) {
        return;
    }

    const unsigned char *p = (const unsigned char *)text;
    while (*p != '\0') {
        uint32_t                cp   = 0;
        int                     used = utf8_next(p, &cp);
        int                     w    = font_advance(cp, font);
        const oncall_glyph_t   *g    = glyph_find(fs, cp);

        if (g == NULL) {
            /* 缺字画空心方框：空白会被误认为排版错了，框一眼就知道这个字没进字表 */
            int bx = pen;
            int by = y + 1;
            int bw = w - 1;
            int bh = fs->px * scale - 2;
            ui_rect(fb, bx, by, bw, 1, black);
            ui_rect(fb, bx, by + bh - 1, bw, 1, black);
            ui_rect(fb, bx, by, 1, bh, black);
            ui_rect(fb, bx + bw - 1, by, 1, bh, black);
            pen += w;
            p += used;
            continue;
        }

        {
            /* 字模存储宽度：中文全格(px)，西文半格(px/2)。
             * stride 必须按字模真实列数算，不能按屏幕推进宽度算。 */
            int            gn     = (g->cp < 0x80 && g->cp != '%') ? (fs->px / 2) : fs->px;
            int            stride = (gn + 7) / 8;
            const uint8_t *bits   = &fs->pool[g->off];

            for (int yy = 0; yy < fs->px; ++yy) {
                const uint8_t *row = &bits[yy * stride];
                for (int xx = 0; xx < gn; ++xx) {
                    if ((row[xx >> 3] >> (7 - (xx & 7))) & 1) {
                        /* scale=2 时一个点铺成 2x2，省掉一档字模 */
                        for (int sy = 0; sy < scale; ++sy) {
                            for (int sx = 0; sx < scale; ++sx) {
                                ui_pixel(fb, pen + xx * scale + sx, y + yy * scale + sy, black);
                            }
                        }
                    }
                }
            }
        }

        pen += w;
        p += used;
    }
}
