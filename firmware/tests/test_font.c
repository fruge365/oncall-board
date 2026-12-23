/*
 * test_font.c — 字模渲染的断言
 *
 * 重点是三件事：字真的被画到帧上、半角宽度是半格、缺字不会静默消失。
 */

#include <stdio.h>
#include <string.h>

#include "epd_frame.h"
#include "font.h"
#include "ui_layout.h"

static int failures = 0;

#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (!(cond)) {                                          \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, msg); \
            failures++;                                         \
        }                                                       \
    } while (0)

static uint8_t frame[EPD_FRAME_BYTES];

static int ink_at(int x, int y)
{
    uint8_t byte = frame[y * EPD_STRIDE + (x >> 3)];
    return !((byte >> (7 - (x & 7))) & 1);
}

static int ink_in(int x0, int y0, int w, int h)
{
    int n = 0;
    for (int y = y0; y < y0 + h; ++y) {
        for (int x = x0; x < x0 + w; ++x) {
            if (x >= 0 && x < EPD_W && y >= 0 && y < EPD_H && ink_at(x, y)) {
                n++;
            }
        }
    }
    return n;
}

int main(void)
{
    /* 1. 宽度口径：半角半格、全角一格 */
    CHECK(font_advance('1', FONT_S) == 6, "12px 下数字应占 6px");
    CHECK(font_advance('1', FONT_M) == 12, "24px 下数字应占 12px");
    CHECK(font_advance(0x5931 /* 失 */, FONT_M) == 24, "24px 汉字应占 24px");
    CHECK(font_advance(0x5931, FONT_XL) == 72, "72px 汉字应占 72px");

    /* 2. 西文能画出来 */
    epd_frame_clear(frame);
    font_draw_to_frame("14:07", 16, 12, FONT_L, 0, frame);
    int ink = ink_in(16, 12, 5 * 24, 48);
    CHECK(ink > 100, "48px 时间应有足量墨点");
    CHECK(ink_in(16 + 5 * 24 + 4, 12, 60, 48) == 0, "不应画到估算宽度之外");

    /* 3. 汉字能画出来，且落在方框内（正常黑字，invert=0） */
    epd_frame_clear(frame);
    font_draw_to_frame("失联", 20, 18, FONT_XL, 0, frame);
    ink = ink_in(20, 18, 2 * 72, 72);
    CHECK(ink > 300, "72px 两个汉字应有大量墨点");
    CHECK(ink_in(20 + 2 * 72 + 2, 18, 30, 72) == 0, "汉字不应溢出两格宽度");

    /* 4. 反色：黑底上的字应该是白的（帧缓冲里 1） */
    for (int i = 0; i < EPD_FRAME_BYTES; ++i) {
        frame[i] = 0x00; /* 整屏黑 */
    }
    font_draw_to_frame("失联", 20, 18, FONT_XL, 1, frame);
    int white = 0;
    for (int y = 18; y < 90; ++y) {
        for (int x = 20; x < 164; ++x) {
            uint8_t b = frame[y * EPD_STRIDE + (x >> 3)];
            if ((b >> (7 - (x & 7))) & 1) {
                white++;
            }
        }
    }
    CHECK(white > 300, "反色模式应把字画成白点");

    /* 5. 缺字画框，不静默消失 */
    epd_frame_clear(frame);
    font_draw_to_frame("龘", 10, 10, FONT_M, 0, frame);
    CHECK(ink_in(10, 10, 24, 24) > 20, "缺字应画出一个可见方框");
    CHECK(ink_in(10 + 26, 10, 24, 24) == 0, "缺字只占一格");

    /* 6. 空串和 NULL 不崩 */
    epd_frame_clear(frame);
    font_draw_to_frame("", 0, 0, FONT_S, 0, frame);
    font_draw_to_frame(NULL, 0, 0, FONT_S, 0, frame);
    CHECK(ink_in(0, 0, EPD_W, 20) == 0, "空串不应画任何东西");

    /* 7. 真版式接上字模后整屏可读：墨量在合理区间 */
    board_model_t model;
    static draw_op_t ops[64];
    display_list_t dl;

    memset(&model, 0, sizeof(model));
    model.hour = 14;
    model.minute = 7;
    model.month = 12;
    model.day = 19;
    strcpy(model.weekday, "周五");
    strcpy(model.note, "14:00 发布");
    model.alarm_lamp = -1;
    const char *names[4] = {"代码仓库", "内网镜像", "云主机", "备份"};
    for (int i = 0; i < 4; ++i) {
        strcpy(model.lamps[i].name, names[i]);
        model.lamps[i].state = (lamp_state_t)i;
        model.lamps[i].metric = i * 4;
        strcpy(model.lamps[i].unit, "%");
    }

    dl_init(&dl, ops, 64);
    ui_layout_ambient(&model, &dl);
    epd_frame_clear(frame);
    epd_frame_render(&dl, frame, font_draw_to_frame, frame);

    int total = 0;
    for (int y = 0; y < EPD_H; ++y) {
        for (int x = 0; x < EPD_W; ++x) {
            if (ink_at(x, y)) {
                total++;
            }
        }
    }
    double ratio = (double)total / (double)(EPD_W * EPD_H);
    printf("常驻页墨量 %.2f%%（%d / %d）\n", ratio * 100.0, total, EPD_W * EPD_H);
    CHECK(ratio > 0.01, "整页应有可见内容");
    CHECK(ratio < 0.20, "整页墨量应低于 20%，否则太糊");

    if (failures == 0) {
        printf("全部通过\n");
        return 0;
    }
    printf("失败 %d 项\n", failures);
    return 1;
}
