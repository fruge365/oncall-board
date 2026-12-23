/*
 * font.c — 子集字模查表与贴图
 *
 * 不依赖 SDK：设备上调用，电脑上的测试也调用同一份代码。
 */

#include <stddef.h>

#include "epd_frame.h"
#include "font.h"
#include "font_cn.h"
#include "ui_layout.h"

typedef struct {
    const oncall_glyph_t *table;
    int count;
    const uint8_t *pool;
    int px;
} fontset_t;

#define SET(tbl, pool, px) {tbl, (int)(sizeof(tbl) / sizeof(tbl[0])), pool, px}

/*
 * 只有三档字模。48px 不单独生成：它是 24px 的两倍放大。
 * 理由很实际——48px 若也做全量一级字要 1MB 点阵，而它只用在时间和
 * 告警页标题上，2 倍放大的锯齿在 400x300 的墨水屏上看不出来。
 */
static const fontset_t font_sets[3] = {
    SET(font_table_12, font_pool_12, 12),
    SET(font_table_24, font_pool_24, 24),
    SET(font_table_72, font_pool_72, 72),
};

/* 返回实际取用的字模，*scale 是放大倍数 */
static const fontset_t *font_pick(uint8_t font, int *scale)
{
    switch (font) {
    case FONT_L:
        *scale = 2;
        return &font_sets[FONT_M];
    case FONT_XL:
        *scale = 1;
        return &font_sets[2];
    case FONT_M:
        *scale = 1;
        return &font_sets[FONT_M];
    case FONT_S:
    default:
        *scale = 1;
        return &font_sets[FONT_S];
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
        *cp = ((uint32_t)(s[0] & 0x0F) << 12) | ((uint32_t)(s[1] & 0x3F) << 6) |
              (s[2] & 0x3F);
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
    int scale = 1;
    const fontset_t *fs = font_pick(font, &scale);
    int w = (codepoint < 0x80) ? fs->px / 2 : fs->px;
    return w * scale;
}

void font_draw_to_frame(const char *text, int x, int y, uint8_t font,
                        int invert, void *frame)
{
    uint8_t *fb = (uint8_t *)frame;
    int scale = 1;
    const fontset_t *fs = font_pick(font, &scale);
    const unsigned char *p = (const unsigned char *)text;
    int pen = x;
    int black = invert ? 0 : 1;

    if (text == NULL || fb == NULL) {
        return;
    }

    while (*p != '\0') {
        uint32_t cp = 0;
        int used = utf8_next(p, &cp);
        int w = font_advance(cp, font);
        const oncall_glyph_t *g = glyph_find(fs, cp);

        if (g == NULL) {
            /* 缺字画一个空心方框：空白会被误认为排版错了，框一眼就知道这个字没进字表 */
            int bx = pen;
            int by = y + 1;
            int bw = w - 1;
            int bh = fs->px - 2;
            epd_frame_rect(fb, bx, by, bw, 1, black);
            epd_frame_rect(fb, bx, by + bh - 1, bw, 1, black);
            epd_frame_rect(fb, bx, by, 1, bh, black);
            epd_frame_rect(fb, bx + bw - 1, by, 1, bh, black);
            pen += w;
            p += used;
            continue;
        }

        {
            int src_w = w / scale;
            int stride = (src_w + 7) / 8;
            const uint8_t *bits = &fs->pool[g->off];
            for (int yy = 0; yy < fs->px; ++yy) {
                const uint8_t *row = &bits[yy * stride];
                for (int xx = 0; xx < src_w; ++xx) {
                    if ((row[xx >> 3] >> (7 - (xx & 7))) & 1) {
                        /* scale=2 时一个点铺成 2x2，省掉一档字模 */
                        for (int sy = 0; sy < scale; ++sy) {
                            for (int sx = 0; sx < scale; ++sx) {
                                epd_frame_pixel(fb, pen + xx * scale + sx,
                                                y + yy * scale + sy, black);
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
