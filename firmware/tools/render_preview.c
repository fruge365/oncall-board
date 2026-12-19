/*
 * render_preview.c — 在电脑上把版式画出来
 *
 * 把 display list 渲染成 400x300 的 1 位位图，输出 PBM。
 * 文字用半调色块占位，用来核对位置与信息密度；真实字模在设备端。
 * 这样在没有硬件的时候也能判断版式是否成立。
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ui_layout.h"

#define W BOARD_W
#define H BOARD_H
#define STRIDE (W / 8)

static unsigned char canvas[H][STRIDE];

static void clear_canvas(void)
{
    memset(canvas, 0, sizeof(canvas));
}

static void set_px(int x, int y, int black)
{
    if (x < 0 || x >= W || y < 0 || y >= H) {
        return;
    }
    if (black) {
        canvas[y][x >> 3] |= (unsigned char)(0x80 >> (x & 7));
    } else {
        canvas[y][x >> 3] &= (unsigned char)~(0x80 >> (x & 7));
    }
}

static void fill_rect(int x, int y, int w, int h, int black)
{
    for (int yy = y; yy < y + h; ++yy) {
        for (int xx = x; xx < x + w; ++xx) {
            set_px(xx, yy, black);
        }
    }
}

static void stroke_rect(int x, int y, int w, int h, int black)
{
    for (int xx = x; xx < x + w; ++xx) {
        set_px(xx, y, black);
        set_px(xx, y + h - 1, black);
    }
    for (int yy = y; yy < y + h; ++yy) {
        set_px(x, yy, black);
        set_px(x + w - 1, yy, black);
    }
}

static void checker_rect(int x, int y, int w, int h, int color)
{
    for (int yy = y; yy < y + h; ++yy) {
        for (int xx = x; xx < x + w; ++xx) {
            if (((xx + yy) & 1) == 0) {
                set_px(xx, yy, color);
            }
        }
    }
}

static void text_block(const char *text, int x, int y, uint8_t font, int invert)
{
    if (text == NULL || text[0] == '\0') {
        return;
    }
    int font_px = ui_font_px(font);
    int width = text_px_width(text, font);
    int cells = 0;
    for (const unsigned char *p = (const unsigned char *)text; *p; ++p) {
        if ((*p & 0xC0) != 0x80) {
            cells++;
        }
    }
    /* 每个字符一格，格内画半调块，字符之间留一点缝。
     * invert=1 时在黑底上画白字，所以半调点取白。 */
    int color = invert ? 0 : 1;
    int cell_w = (cells > 0) ? width / cells : width;
    for (int i = 0; i < cells; ++i) {
        checker_rect(x + i * cell_w, y, cell_w - 1, font_px, color);
    }
}

static void draw_disc(int cx, int cy, int r, int filled)
{
    for (int yy = -r; yy <= r; ++yy) {
        for (int xx = -r; xx <= r; ++xx) {
            int d2 = xx * xx + yy * yy;
            if (filled) {
                if (d2 <= r * r) {
                    set_px(cx + xx, cy + yy, 1);
                }
            } else if (d2 <= r * r && d2 >= (r - 2) * (r - 2)) {
                set_px(cx + xx, cy + yy, 1);
            }
        }
    }
}

static void draw_symbol(int state, int x, int y, int size)
{
    int cx = x + size / 2;
    int cy = y + size / 2;
    int r = size / 2;

    switch (state) {
    case LAMP_OK:
        draw_disc(cx, cy, r, 1);
        break;
    case LAMP_DEGRADED:
        draw_disc(cx, cy, r, 0);
        break;
    case LAMP_DOWN:
        for (int i = 0; i < size; ++i) {
            set_px(x + i, y + i, 1);
            set_px(x + i, y + size - 1 - i, 1);
            if (i > 0) {
                set_px(x + i - 1, y + i, 1);
                set_px(x + i, y + i - 1, 1);
            }
        }
        break;
    case LAMP_UNKNOWN:
    default:
        /* 问号 = 上方圆弧 + 下方一点 */
        for (int deg = 180; deg <= 360; deg += 3) {
            double rad = deg * 3.14159265 / 180.0;
            set_px(cx + (int)(r * 0.8 * cos(rad)), cy - r / 4 + (int)(r * 0.8 * sin(rad)), 1);
        }
        draw_disc(cx, cy + (int)(r * 0.75), 2, 1);
        break;
    }
}

static int render(const display_list_t *dl)
{
    clear_canvas();

    for (int i = 0; i < dl->count; ++i) {
        const draw_op_t *op = &dl->ops[i];
        switch (op->kind) {
        case OP_CLEAR:
            clear_canvas();
            break;
        case OP_FILL:
            fill_rect(op->x, op->y, op->w, op->h, op->invert ? 1 : 0);
            break;
        case OP_RECT:
            stroke_rect(op->x, op->y, op->w, op->h, 1);
            break;
        case OP_HLINE:
            fill_rect(op->x, op->y, op->w, op->h, 1);
            break;
        case OP_TEXT:
            text_block(op->text, op->x, op->y, op->font, op->invert);
            break;
        case OP_SYMBOL:
            draw_symbol(op->symbol, op->x, op->y, op->w);
            break;
        default:
            break;
        }
    }
    return 0;
}

static int write_pbm(const char *path)
{
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        perror(path);
        return -1;
    }
    fprintf(fp, "P4\n%d %d\n", W, H);
    for (int y = 0; y < H; ++y) {
        fwrite(canvas[y], 1, STRIDE, fp);
    }
    fclose(fp);
    return 0;
}

static void fill_demo_model(board_model_t *m)
{
    memset(m, 0, sizeof(*m));
    m->hour = 14;
    m->minute = 7;
    m->month = 12;
    m->day = 19;
    strcpy(m->weekday, "周五");
    strcpy(m->note, "14:00 发布");
    m->alarm_lamp = 2;
    strcpy(m->alarm_since, "15:42");

    strcpy(m->lamps[0].name, "代码仓库");
    m->lamps[0].state = LAMP_OK;
    m->lamps[0].metric = 3;
    strcpy(m->lamps[0].unit, "个");

    strcpy(m->lamps[1].name, "内网镜像");
    m->lamps[1].state = LAMP_DEGRADED;
    m->lamps[1].metric = 2;
    strcpy(m->lamps[1].unit, "h");

    strcpy(m->lamps[2].name, "云主机");
    m->lamps[2].state = LAMP_DOWN;
    m->lamps[2].metric = 12;
    strcpy(m->lamps[2].unit, "%");

    strcpy(m->lamps[3].name, "备份");
    m->lamps[3].state = LAMP_UNKNOWN;
    m->lamps[3].metric = 0;
    strcpy(m->lamps[3].unit, "d");

    strcpy(m->question, "磁盘还剩多少");
    strcpy(m->answer[0], "12% · 约 6 天");
    strcpy(m->answer[1], "按当前增速");
    m->answer_lines = 2;
}

int main(void)
{
    board_model_t model;
    draw_op_t storage[64];
    display_list_t dl;

    fill_demo_model(&model);

    dl_init(&dl, storage, 64);
    ui_layout_ambient(&model, &dl);
    render(&dl);
    if (write_pbm("build/ambient.pbm") != 0) {
        return 1;
    }
    printf("build/ambient.pbm  指令 %d 条\n", dl.count);

    dl_init(&dl, storage, 64);
    ui_layout_alert(&model, &dl);
    render(&dl);
    if (write_pbm("build/alert.pbm") != 0) {
        return 1;
    }
    printf("build/alert.pbm    指令 %d 条\n", dl.count);

    dl_init(&dl, storage, 64);
    ui_layout_answer(&model, &dl);
    render(&dl);
    if (write_pbm("build/answer.pbm") != 0) {
        return 1;
    }
    printf("build/answer.pbm   指令 %d 条\n", dl.count);

    return 0;
}
