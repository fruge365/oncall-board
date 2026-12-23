/*
 * ui_frame.c — 帧缓冲绘制实现
 */

#include "ui_frame.h"

#include <string.h>

/* 经典 5x7 点阵，每字符 5 列，每列 bit0 为最上一行 */
static const uint8_t font5x7[96][5] = {
    [' ' - 32] = {0x00, 0x00, 0x00, 0x00, 0x00},
    ['!' - 32] = {0x00, 0x00, 0x5F, 0x00, 0x00},
    ['-' - 32] = {0x08, 0x08, 0x08, 0x08, 0x08},
    ['.' - 32] = {0x00, 0x60, 0x60, 0x00, 0x00},
    ['/' - 32] = {0x20, 0x10, 0x08, 0x04, 0x02},
    ['0' - 32] = {0x3E, 0x51, 0x49, 0x45, 0x3E},
    ['1' - 32] = {0x00, 0x42, 0x7F, 0x40, 0x00},
    ['2' - 32] = {0x42, 0x61, 0x51, 0x49, 0x46},
    ['3' - 32] = {0x21, 0x41, 0x45, 0x4B, 0x31},
    ['4' - 32] = {0x18, 0x14, 0x12, 0x7F, 0x10},
    ['5' - 32] = {0x27, 0x45, 0x45, 0x45, 0x39},
    ['6' - 32] = {0x3C, 0x4A, 0x49, 0x49, 0x30},
    ['7' - 32] = {0x01, 0x71, 0x09, 0x05, 0x03},
    ['8' - 32] = {0x36, 0x49, 0x49, 0x49, 0x36},
    ['9' - 32] = {0x06, 0x49, 0x49, 0x29, 0x1E},
    [':' - 32] = {0x00, 0x36, 0x36, 0x00, 0x00},
    ['?' - 32] = {0x02, 0x01, 0x51, 0x09, 0x06},
    ['A' - 32] = {0x7E, 0x11, 0x11, 0x11, 0x7E},
    ['B' - 32] = {0x7F, 0x49, 0x49, 0x49, 0x36},
    ['C' - 32] = {0x3E, 0x41, 0x41, 0x41, 0x22},
    ['D' - 32] = {0x7F, 0x41, 0x41, 0x22, 0x1C},
    ['E' - 32] = {0x7F, 0x49, 0x49, 0x49, 0x41},
    ['F' - 32] = {0x7F, 0x09, 0x09, 0x09, 0x01},
    ['G' - 32] = {0x3E, 0x41, 0x49, 0x49, 0x7A},
    ['H' - 32] = {0x7F, 0x08, 0x08, 0x08, 0x7F},
    ['I' - 32] = {0x00, 0x41, 0x7F, 0x41, 0x00},
    ['J' - 32] = {0x20, 0x40, 0x41, 0x3F, 0x01},
    ['K' - 32] = {0x7F, 0x08, 0x14, 0x22, 0x41},
    ['L' - 32] = {0x7F, 0x40, 0x40, 0x40, 0x40},
    ['M' - 32] = {0x7F, 0x02, 0x0C, 0x02, 0x7F},
    ['N' - 32] = {0x7F, 0x04, 0x08, 0x10, 0x7F},
    ['O' - 32] = {0x3E, 0x41, 0x41, 0x41, 0x3E},
    ['P' - 32] = {0x7F, 0x09, 0x09, 0x09, 0x06},
    ['Q' - 32] = {0x3E, 0x41, 0x51, 0x21, 0x5E},
    ['R' - 32] = {0x7F, 0x09, 0x19, 0x29, 0x46},
    ['S' - 32] = {0x46, 0x49, 0x49, 0x49, 0x31},
    ['T' - 32] = {0x01, 0x01, 0x7F, 0x01, 0x01},
    ['U' - 32] = {0x3F, 0x40, 0x40, 0x40, 0x3F},
    ['V' - 32] = {0x1F, 0x20, 0x40, 0x20, 0x1F},
    ['W' - 32] = {0x3F, 0x40, 0x38, 0x40, 0x3F},
    ['X' - 32] = {0x63, 0x14, 0x08, 0x14, 0x63},
    ['Y' - 32] = {0x07, 0x08, 0x70, 0x08, 0x07},
    ['Z' - 32] = {0x61, 0x51, 0x49, 0x45, 0x43},
};

void ui_clear(uint8_t *fb, int white)
{
    memset(fb, white ? 0xFF : 0x00, UI_FRAME_BYTES);
}

void ui_pixel(uint8_t *fb, int x, int y, int black)
{
    if (x < 0 || y < 0 || x >= UI_W || y >= UI_H) {
        return;
    }
    /* 驱动 __epd_fb_convert 的约定是 LSB-first：bit0 才是行内最左边的像素，
     * 它内部再 reverse 成面板要的 MSB-first。这里按 LSB-first 落位。 */
    uint8_t        mask = (uint8_t)(0x01u << (x & 7));
    uint8_t *const p    = &fb[y * UI_STRIDE + (x >> 3)];
    if (black) {
        *p &= (uint8_t)~mask;
    } else {
        *p |= mask;
    }
}

void ui_hline(uint8_t *fb, int x, int y, int w, int black)
{
    for (int i = 0; i < w; i++) {
        ui_pixel(fb, x + i, y, black);
    }
}

void ui_vline(uint8_t *fb, int x, int y, int h, int black)
{
    for (int i = 0; i < h; i++) {
        ui_pixel(fb, x, y + i, black);
    }
}

void ui_rect(uint8_t *fb, int x, int y, int w, int h, int black)
{
    if (w <= 0 || h <= 0) {
        return;
    }
    ui_hline(fb, x, y, w, black);
    ui_hline(fb, x, y + h - 1, w, black);
    ui_vline(fb, x, y, h, black);
    ui_vline(fb, x + w - 1, y, h, black);
}

void ui_fill_rect(uint8_t *fb, int x, int y, int w, int h, int black)
{
    for (int j = 0; j < h; j++) {
        ui_hline(fb, x, y + j, w, black);
    }
}

/* 中点画圆，fill=1 时填充 */
void ui_circle(uint8_t *fb, int cx, int cy, int r, int black, int fill)
{
    if (r <= 0) {
        return;
    }
    int x = r;
    int y = 0;
    int err = 1 - r;

    while (x >= y) {
        if (fill) {
            ui_hline(fb, cx - x, cy + y, 2 * x + 1, black);
            ui_hline(fb, cx - x, cy - y, 2 * x + 1, black);
            ui_hline(fb, cx - y, cy + x, 2 * y + 1, black);
            ui_hline(fb, cx - y, cy - x, 2 * y + 1, black);
        } else {
            ui_pixel(fb, cx + x, cy + y, black);
            ui_pixel(fb, cx - x, cy + y, black);
            ui_pixel(fb, cx + x, cy - y, black);
            ui_pixel(fb, cx - x, cy - y, black);
            ui_pixel(fb, cx + y, cy + x, black);
            ui_pixel(fb, cx - y, cy + x, black);
            ui_pixel(fb, cx + y, cy - x, black);
            ui_pixel(fb, cx - y, cy - x, black);
        }
        y++;
        if (err < 0) {
            err += 2 * y + 1;
        } else {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

static const uint8_t *ui_glyph(char c)
{
    unsigned char uc = (unsigned char)c;
    if (uc < 32 || uc > 126) {
        uc = ' ';
    }
    return font5x7[uc - 32];
}

void ui_text(uint8_t *fb, int x, int y, const char *s, int scale, int black)
{
    if (scale < 1 || s == NULL) {
        return;
    }
    int cx = x;
    for (const char *p = s; *p != '\0'; p++) {
        const uint8_t *g = ui_glyph(*p);
        for (int col = 0; col < 5; col++) {
            uint8_t bits = g[col];
            for (int row = 0; row < 7; row++) {
                if ((bits & (uint8_t)(1u << row)) == 0) {
                    continue;
                }
                if (scale == 1) {
                    ui_pixel(fb, cx + col, y + row, black);
                } else {
                    ui_fill_rect(fb, cx + col * scale, y + row * scale, scale, scale, black);
                }
            }
        }
        cx += 6 * scale;
    }
}

int ui_text_width(const char *s, int scale)
{
    if (s == NULL || *s == '\0') {
        return 0;
    }
    return (int)strlen(s) * 6 * scale - scale;
}

int ui_text_height(int scale)
{
    return 7 * scale;
}
