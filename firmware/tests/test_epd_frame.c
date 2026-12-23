/*
 * test_epd_frame.c — 帧缓冲的像素级断言
 *
 * 这块屏的位序和极性一旦搞反，整屏会变成负片。
 * 所以这里不测"看起来对不对"，只测位移、位序、极性、差异包围盒。
 */

#include <stdio.h>
#include <string.h>

#include "epd_frame.h"
#include "ui_layout.h"

static int failures = 0;

#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (!(cond)) {                                          \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, msg); \
            failures++;                                         \
        }                                                       \
    } while (0)

static int bit_at(const uint8_t *fb, int x, int y)
{
    uint8_t byte = fb[y * EPD_STRIDE + (x >> 3)];
    return (byte >> (7 - (x & 7))) & 1;
}

static uint8_t frame[EPD_FRAME_BYTES];
static uint8_t other[EPD_FRAME_BYTES];

int main(void)
{
    /* 1. 帧尺寸符合 NOTE4 的 1bpp 约定 */
    CHECK(EPD_FRAME_BYTES == 15000, "整帧应为 15000 字节");
    CHECK(EPD_STRIDE == 50, "每行应为 50 字节");

    /* 2. 清屏是全白，不是全黑 */
    memset(frame, 0x00, sizeof(frame));
    epd_frame_clear(frame);
    int all_white = 1;
    for (int i = 0; i < EPD_FRAME_BYTES; ++i) {
        if (frame[i] != 0xFF) {
            all_white = 0;
            break;
        }
    }
    CHECK(all_white, "清屏后应全为 0xFF（白）");

    /* 3. 画一个黑点：bit 清零，且落在正确的字节和位上 */
    epd_frame_pixel(frame, 0, 0, 1);
    CHECK(bit_at(frame, 0, 0) == 0, "左上角画黑点后应为 0");
    CHECK(bit_at(frame, 1, 0) == 1, "相邻像素不应受影响");
    epd_frame_pixel(frame, 399, 299, 1);
    CHECK(bit_at(frame, 399, 299) == 0, "右下角应可寻址");
    CHECK(frame[299 * EPD_STRIDE + 49] == 0xFE, "x=399 应对应最后一字节的 bit0");

    /* 4. 越界写不崩溃也不改数据 */
    epd_frame_clear(frame);
    epd_frame_pixel(frame, -1, 10, 1);
    epd_frame_pixel(frame, 400, 10, 1);
    epd_frame_pixel(frame, 10, 300, 1);
    int untouched = 1;
    for (int i = 0; i < EPD_FRAME_BYTES; ++i) {
        if (frame[i] != 0xFF) {
            untouched = 0;
            break;
        }
    }
    CHECK(untouched, "越界写不应产生像素");

    /* 5. OP_FILL invert=1 是黑底（告警页），与预览渲染器的语义一致 */
    draw_op_t ops[8];
    display_list_t dl;
    dl_init(&dl, ops, 8);
    draw_op_t fill;
    memset(&fill, 0, sizeof(fill));
    fill.kind = OP_FILL;
    fill.x = 0;
    fill.y = 0;
    fill.w = 8;
    fill.h = 1;
    fill.invert = 1;
    dl_push(&dl, &fill);

    epd_frame_clear(frame);
    epd_frame_render(&dl, frame, NULL, NULL);
    CHECK(bit_at(frame, 0, 0) == 0 && bit_at(frame, 7, 0) == 0, "invert=1 的 FILL 应画黑");
    CHECK(bit_at(frame, 8, 0) == 1, "FILL 宽度之外的像素应保持白");

    /* 6. 全部四个符号都能画出像素，且不越界 */
    for (int state = LAMP_OK; state <= LAMP_UNKNOWN; ++state) {
        dl_init(&dl, ops, 8);
        draw_op_t sym;
        memset(&sym, 0, sizeof(sym));
        sym.kind = OP_SYMBOL;
        sym.x = 370;
        sym.y = 280;
        sym.w = 24;
        sym.h = 24;
        sym.symbol = (uint8_t)state;
        dl_push(&dl, &sym);

        epd_frame_clear(frame);
        epd_frame_render(&dl, frame, NULL, NULL);
        int painted = 0;
        for (int yy = 280; yy < 300; ++yy) {
            for (int xx = 370; xx < 394; ++xx) {
                if (bit_at(frame, xx, yy) == 0) {
                    painted++;
                }
            }
        }
        CHECK(painted > 10, "符号应画出足量像素");
        CHECK(bit_at(frame, 393, 299) == 1, "符号不应溢出自身方框");
    }

    /* 7. 差异包围盒：相同帧无差异 */
    epd_frame_clear(frame);
    memcpy(other, frame, sizeof(frame));
    CHECK(epd_frame_diff(frame, other, NULL, NULL, NULL, NULL) == 0, "相同帧应无差异");

    /* 8. 差异包围盒：只改一处时框住那一点 */
    epd_frame_pixel(other, 100, 50, 1);
    int dx = 0, dy = 0, dw = 0, dh = 0;
    CHECK(epd_frame_diff(frame, other, &dx, &dy, &dw, &dh) == 1, "应有差异");
    CHECK(dx == 100 && dy == 50 && dw == 1 && dh == 1, "包围盒应正好是一点");

    /* 9. 差异跨行跨列时包围盒覆盖两端 */
    epd_frame_clear(other);
    epd_frame_pixel(other, 20, 30, 1);
    epd_frame_pixel(other, 300, 200, 1);
    CHECK(epd_frame_diff(frame, other, &dx, &dy, &dw, &dh) == 1, "应有差异");
    CHECK(dx == 20 && dy == 30 && dw == 281 && dh == 171, "包围盒应覆盖两点");

    /* 10. 真版式能整屏渲染，且不溢出 */
    board_model_t model;
    memset(&model, 0, sizeof(model));
    model.hour = 14;
    model.minute = 7;
    model.month = 12;
    model.day = 19;
    strcpy(model.weekday, "周五");
    strcpy(model.note, "14:00 发布");
    model.alarm_lamp = 2;
    strcpy(model.alarm_since, "15:42");
    for (int i = 0; i < BOARD_LAMPS; ++i) {
        model.lamps[i].state = (lamp_state_t)i;
        model.lamps[i].metric = i * 10;
        snprintf(model.lamps[i].name, sizeof(model.lamps[i].name), "灯%d", i);
        strcpy(model.lamps[i].unit, "%");
    }

    /* 真版式的指令条数远超 8 条，用大容量队列 */
    static draw_op_t big[64];
    dl_init(&dl, big, 64);
    ui_layout_ambient(&model, &dl);
    CHECK(dl.count > 10, "常驻页应产生十余条指令");
    CHECK(dl.overflow == 0, "40 条容量内不应溢出");

    epd_frame_clear(frame);
    epd_frame_render(&dl, frame, NULL, NULL);
    int ink = 0;
    for (int yy = 0; yy < EPD_H; ++yy) {
        for (int xx = 0; xx < EPD_W; ++xx) {
            if (bit_at(frame, xx, yy) == 0) {
                ink++;
            }
        }
    }
    CHECK(ink > 500, "常驻页应画出内容");
    CHECK(ink < EPD_W * EPD_H / 2, "黑白屏上墨量应远小于一半，否则太糊");

    /* 11. 局刷抠图：紧密位图，每行从新字节开始，不能沿用整帧的 50 字节行长 */
    {
        static uint8_t crop[EPD_FRAME_BYTES];
        epd_frame_clear(frame);
        epd_frame_rect(frame, 13, 7, 10, 5, 1);
        int n = epd_frame_crop(frame, 13, 7, 10, 5, crop, (int)sizeof(crop));
        CHECK(n == 2 * 5, "10 像素宽应为 2 字节一行");

        int ok = 1;
        for (int i = 0; i < 5; i++) {
            for (int j = 0; j < 10; j++) {
                int src_bit = bit_at(frame, 13 + j, 7 + i);
                int dst_bit = (crop[i * 2 + (j >> 3)] >> (7 - (j & 7))) & 1;
                if (src_bit != dst_bit) {
                    ok = 0;
                }
            }
        }
        CHECK(ok, "抠图后每个像素应与原帧一致");
        CHECK(crop[0] == 0x00 && crop[1] == 0x3F, "10 位黑 + 行尾 6 位补白");

        epd_frame_clear(frame);
        epd_frame_pixel(frame, 100, 100, 1);
        epd_frame_pixel(frame, 101, 100, 1);
        epd_frame_pixel(frame, 102, 100, 1);
        n = epd_frame_crop(frame, 100, 100, 3, 1, crop, (int)sizeof(crop));
        CHECK(n == 1, "3 像素宽只占 1 字节");
        CHECK(crop[0] == 0x1F, "3 位黑 + 行尾 5 位补白 = 0x1F");

        CHECK(epd_frame_crop(frame, 395, 10, 10, 10, crop, (int)sizeof(crop)) < 0,
              "超出右边界应拒绝");
        CHECK(epd_frame_crop(frame, 10, 10, 10, 10, crop, 2) < 0,
              "目标缓冲不足应拒绝");
    }

    if (failures == 0) {
        printf("全部通过\n");
        return 0;
    }
    printf("失败 %d 项\n", failures);
    return 1;
}
