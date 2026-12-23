/*
 * epd_frame.c — 帧缓冲与符号栅格化
 *
 * 全部纯 C，不引用任何 SDK。设备上由 port 层把 fb 交给 SSD2683 驱动，
 * 电脑上用 tests/test_epd_frame.c 验证像素级行为。
 */

#include <string.h>

#include "epd_frame.h"

/* 符号画得比一个字符大一点，边缘留 1 px 以免和名字粘在一起 */
#define SYM_INSET 1

void epd_frame_clear(uint8_t *fb)
{
    if (fb == NULL) {
        return;
    }
    /* 1 = 白。注意不是 0x00：0x00 是整屏黑。 */
    memset(fb, 0xFF, EPD_FRAME_BYTES);
}

void epd_frame_pixel(uint8_t *fb, int x, int y, int black)
{
    if (fb == NULL || x < 0 || x >= EPD_W || y < 0 || y >= EPD_H) {
        return;
    }
    uint8_t mask = (uint8_t)(0x80 >> (x & 7));
    uint8_t *byte = &fb[y * EPD_STRIDE + (x >> 3)];
    if (black) {
        *byte &= (uint8_t)~mask;
    } else {
        *byte |= mask;
    }
}

void epd_frame_rect(uint8_t *fb, int x, int y, int w, int h, int black)
{
    for (int yy = y; yy < y + h; ++yy) {
        for (int xx = x; xx < x + w; ++xx) {
            epd_frame_pixel(fb, xx, yy, black);
        }
    }
}

static void frame_disc(uint8_t *fb, int cx, int cy, int r, int filled, int black)
{
    for (int yy = -r; yy <= r; ++yy) {
        for (int xx = -r; xx <= r; ++xx) {
            int d2 = xx * xx + yy * yy;
            if (filled) {
                if (d2 <= r * r) {
                    epd_frame_pixel(fb, cx + xx, cy + yy, black);
                }
            } else if (d2 <= r * r && d2 >= (r - 2) * (r - 2)) {
                epd_frame_pixel(fb, cx + xx, cy + yy, black);
            }
        }
    }
}

/*
 * 四个状态符号。形状是唯一的区分手段——这块屏只有黑白，
 * 没有颜色可用，所以在缩到 24px 时也要能一眼分开。
 */
static void frame_symbol(uint8_t *fb, int state, int x, int y, int size, int invert)
{
    int black = invert ? 0 : 1;
    int cx = x + size / 2;
    int cy = y + size / 2;
    int r = size / 2 - SYM_INSET;

    switch (state) {
    case LAMP_OK:
        frame_disc(fb, cx, cy, r, 1, black);
        break;
    case LAMP_DEGRADED:
        frame_disc(fb, cx, cy, r, 0, black);
        break;
    case LAMP_DOWN:
        for (int i = -r; i <= r; ++i) {
            epd_frame_pixel(fb, cx + i, cy + i, black);
            epd_frame_pixel(fb, cx + i, cy - i, black);
            epd_frame_pixel(fb, cx + i + 1, cy + i, black);
            epd_frame_pixel(fb, cx + i, cy - i + 1, black);
        }
        break;
    case LAMP_UNKNOWN:
    default: {
        /* 问号 = 上凸的弧 + 下方一点。弧用整数抛物线近似，不引入 math.h */
        int ar = (r * 3) / 4;
        if (ar < 3) {
            ar = 3;
        }
        for (int xx = -ar; xx <= ar; ++xx) {
            int hh = ar - (xx * xx) / (2 * ar);
            epd_frame_pixel(fb, cx + xx, cy - hh, black);
            epd_frame_pixel(fb, cx + xx, cy - hh + 1, black);
        }
        frame_disc(fb, cx, cy + r / 2 + 1, 2, 1, black);
        break;
    }
    }
}

void epd_frame_render(const display_list_t *dl, uint8_t *fb,
                      epd_text_fn text_fn, void *user)
{
    if (fb == NULL) {
        return;
    }

    for (int i = 0; dl != NULL && i < dl->count; ++i) {
        const draw_op_t *op = &dl->ops[i];
        switch (op->kind) {
        case OP_CLEAR:
            epd_frame_clear(fb);
            break;
        case OP_FILL:
            epd_frame_rect(fb, op->x, op->y, op->w, op->h, op->invert ? 1 : 0);
            break;
        case OP_RECT:
            epd_frame_rect(fb, op->x, op->y, op->w, 1, 1);
            epd_frame_rect(fb, op->x, op->y + op->h - 1, op->w, 1, 1);
            epd_frame_rect(fb, op->x, op->y, 1, op->h, 1);
            epd_frame_rect(fb, op->x + op->w - 1, op->y, 1, op->h, 1);
            break;
        case OP_HLINE:
            epd_frame_rect(fb, op->x, op->y, op->w, op->h, 1);
            break;
        case OP_TEXT:
            if (text_fn != NULL) {
                text_fn(op->text, op->x, op->y, op->font, op->invert, user);
            }
            break;
        case OP_SYMBOL:
            frame_symbol(fb, op->symbol, op->x, op->y, op->w, op->invert);
            break;
        default:
            break;
        }
    }
}

int epd_frame_diff(const uint8_t *prev, const uint8_t *cur,
                   int *x, int *y, int *w, int *h)
{
    int min_x = EPD_W, min_y = EPD_H, max_x = -1, max_y = -1;

    if (prev == NULL || cur == NULL) {
        return 0;
    }

    for (int row = 0; row < EPD_H; ++row) {
        const uint8_t *pa = &prev[row * EPD_STRIDE];
        const uint8_t *pb = &cur[row * EPD_STRIDE];
        if (memcmp(pa, pb, EPD_STRIDE) == 0) {
            continue;
        }
        if (row < min_y) {
            min_y = row;
        }
        max_y = row;
        for (int col = 0; col < EPD_STRIDE; ++col) {
            uint8_t diff = (uint8_t)(pa[col] ^ pb[col]);
            if (diff == 0) {
                continue;
            }
            for (int bit = 0; bit < 8; ++bit) {
                if (diff & (0x80 >> bit)) {
                    int px = col * 8 + bit;
                    if (px < min_x) {
                        min_x = px;
                    }
                    if (px > max_x) {
                        max_x = px;
                    }
                }
            }
        }
    }

    if (max_x < 0) {
        return 0;
    }
    if (x != NULL) {
        *x = min_x;
    }
    if (y != NULL) {
        *y = min_y;
    }
    if (w != NULL) {
        *w = max_x - min_x + 1;
    }
    if (h != NULL) {
        *h = max_y - min_y + 1;
    }
    return 1;
}

int epd_frame_crop(const uint8_t *fb, int x, int y, int w, int h,
                   uint8_t *dst, int dst_size)
{
    if (fb == NULL || dst == NULL) {
        return -1;
    }
    if (x < 0 || y < 0 || w <= 0 || h <= 0) {
        return -1;
    }
    if (x + w > EPD_W || y + h > EPD_H) {
        return -1;
    }
    int dst_stride = (w + 7) / 8;
    int need = dst_stride * h;
    if (dst_size < need) {
        return -1;
    }

    for (int i = 0; i < h; i++) {
        const uint8_t *src = fb + (size_t)(y + i) * EPD_STRIDE;
        uint8_t *out = dst + (size_t)i * dst_stride;
        /* 先铺白：宽度不是 8 的倍数时，行尾多出来的位就是白，
         * 万一驱动按整字节读，多出来的是白边而不是一条黑线。 */
        for (int j = 0; j < dst_stride; j++) {
            out[j] = 0xFF;
        }
        for (int j = 0; j < w; j++) {
            int sx = x + j;
            int bit = (src[sx >> 3] >> (7 - (sx & 7))) & 1;
            /* 1=白保持置位，只把黑（0）清掉，极性不变 */
            if (!bit) {
                out[j >> 3] &= (uint8_t)~(1u << (7 - (j & 7)));
            }
        }
    }
    return need;
}
