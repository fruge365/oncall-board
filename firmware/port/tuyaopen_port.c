/*
 * tuyaopen_port.c — HAL 在 TuyaOpen 上的实现骨架
 *
 * 这里有意只留骨架。SDK 的函数名随版本变动，写死一个猜的名字
 * 只会在编译时炸一次，还会让后来的人以为这条路已经验证过。
 * 硬件到位后按手上这版 SDK 把 TODO 填掉，其余代码一行不用改。
 *
 * 编译：在 TuyaOpen 的构建系统里带上 -DONCALL_PORT_TUYAOPEN，
 * 并把本文件加入应用源文件列表。
 */

#include <stddef.h>
#include <string.h>

#include "hal.h"

#ifdef ONCALL_PORT_TUYAOPEN

/* TODO: 按实际 SDK 版本包含显示与网络头文件，例如
 *   #include "tal_display.h"
 *   #include "tuya_iot.h"
 * 具体名字以 TuyaOpen 仓库当前版本为准。 */

#endif /* ONCALL_PORT_TUYAOPEN */

/* ------------------------------------------------------------------ */
/* 屏幕：黑白 400x300，1bpp，页内缓存一整屏                             */
/* ------------------------------------------------------------------ */

#define FB_STRIDE (BOARD_W / 8)
#define FB_BYTES (FB_STRIDE * BOARD_H)

static unsigned char framebuffer[FB_BYTES];

static void fb_clear(void)
{
    memset(framebuffer, 0, sizeof(framebuffer));
}

static void fb_set(int x, int y, int black)
{
    if (x < 0 || x >= BOARD_W || y < 0 || y >= BOARD_H) {
        return;
    }
    if (black) {
        framebuffer[y * FB_STRIDE + (x >> 3)] |= (unsigned char)(0x80 >> (x & 7));
    } else {
        framebuffer[y * FB_STRIDE + (x >> 3)] &= (unsigned char)~(0x80 >> (x & 7));
    }
}

static int port_flush(const display_list_t *dl, int full_refresh)
{
    if (dl == NULL) {
        return -1;
    }

    /* 指令 → 帧缓存。字形渲染在 port 层完成，因为字模由构建期决定。 */
    for (int i = 0; i < dl->count; ++i) {
        const draw_op_t *op = &dl->ops[i];
        switch (op->kind) {
        case OP_CLEAR:
            fb_clear();
            break;
        case OP_FILL:
            for (int y = op->y; y < op->y + op->h; ++y) {
                for (int x = op->x; x < op->x + op->w; ++x) {
                    fb_set(x, y, op->invert ? 1 : 0);
                }
            }
            break;
        case OP_RECT:
            for (int x = op->x; x < op->x + op->w; ++x) {
                fb_set(x, op->y, 1);
                fb_set(x, op->y + op->h - 1, 1);
            }
            for (int y = op->y; y < op->y + op->h; ++y) {
                fb_set(op->x, y, 1);
                fb_set(op->x + op->w - 1, y, 1);
            }
            break;
        case OP_HLINE:
            for (int y = op->y; y < op->y + op->h; ++y) {
                for (int x = op->x; x < op->x + op->w; ++x) {
                    fb_set(x, y, 1);
                }
            }
            break;
        case OP_TEXT:
            /* TODO: 用子集字模把 op->text 逐字贴到 (op->x, op->y)，
             * 字号由 op->font 决定，op->invert 决定前景反色。 */
            break;
        case OP_SYMBOL:
            /* TODO: 四个符号是矢量画的，圆/环/叉/问号，按 op->symbol 分支。 */
            break;
        default:
            break;
        }
    }

    /* TODO: 调 SDK 把 framebuffer 推到屏上。
     * full_refresh=1 走整屏刷；否则只刷相邻两屏的差异区域。
     * 黑白屏的局部刷新是这个作品省电的关键，别退化成整屏刷。 */
    (void)full_refresh;
    return -1;
}

/* ------------------------------------------------------------------ */
/* 云端取数                                                            */
/* ------------------------------------------------------------------ */

static int port_fetch(board_model_t *out)
{
    if (out == NULL) {
        return -1;
    }
    /* TODO: 读云端下发的 DP（四个灯位的 state/metric/unit、alarm_lamp、note），
     * 填进 out。没有新数据时返回 0 保留旧值，避免屏上闪一下空白。 */
    return -1;
}

/* ------------------------------------------------------------------ */
/* 语音问答                                                            */
/* ------------------------------------------------------------------ */

static int port_upload(const int16_t *pcm, int samples, char *answer, int answer_cap)
{
    if (pcm == NULL || samples <= 0 || answer == NULL || answer_cap <= 0) {
        return -1;
    }
    /* TODO: PCM 上传 → 云端 ASR → 大模型回答 → 压成四行。
     * 压缩逻辑在 agent/compact.py，云端做完再下发，设备端不做文本处理。 */
    return -1;
}

/* ------------------------------------------------------------------ */
/* 睡眠                                                                */
/* ------------------------------------------------------------------ */

static void port_sleep(uint32_t ms)
{
    /* TODO: 无事件时进深睡，RTC 定时或按键唤醒。毫秒到 tick 的换算按 SDK 走。 */
    (void)ms;
}

/* ------------------------------------------------------------------ */

static const hal_t tuyaopen_hal = {
    .flush = port_flush,
    .fetch = port_fetch,
    .upload = port_upload,
    .sleep = port_sleep,
};

const hal_t *hal_get(void)
{
    return &tuyaopen_hal;
}
