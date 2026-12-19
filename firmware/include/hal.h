/*
 * hal.h — 绘制指令与适配层接口
 *
 * 应用层不直接操作屏幕。它只生成一串绘制指令（display list），
 * 由适配层翻译成具体 SDK 的调用。这样应用层能在电脑上编译、
 * 能被单元测试覆盖，换平台只改适配层。
 *
 * 适配层在设备上按 TuyaOpen 官方 API 实现，见 firmware/README.md。
 */

#ifndef HAL_H
#define HAL_H

#include <stdint.h>
#include "board_types.h"

typedef enum {
    OP_CLEAR = 0,   /* 整屏填白 */
    OP_FILL = 1,    /* 填一块区域，颜色由 invert 决定 */
    OP_RECT = 2,    /* 描边矩形 */
    OP_HLINE = 3,   /* 横线 */
    OP_TEXT = 4,    /* 文本 */
    OP_SYMBOL = 5   /* 灯位符号 */
} op_kind_t;

typedef enum {
    FONT_S = 0,     /* 12 px */
    FONT_M = 1,     /* 24 px */
    FONT_L = 2,     /* 48 px */
    FONT_XL = 3     /* 72 px */
} font_size_t;

typedef struct {
    op_kind_t kind;
    int16_t x;
    int16_t y;
    int16_t w;
    int16_t h;
    uint8_t font;       /* font_size_t */
    uint8_t symbol;     /* lamp_state_t，仅 OP_SYMBOL 使用 */
    uint8_t invert;     /* 1 = 黑底白字 */
    char text[BOARD_LINE_MAX];
} draw_op_t;

typedef struct {
    draw_op_t *ops;
    int cap;
    int count;
    int overflow;       /* 指令超出容量时置 1，便于定位布局过于复杂 */
} display_list_t;

void dl_init(display_list_t *dl, draw_op_t *storage, int cap);
int dl_push(display_list_t *dl, const draw_op_t *op);
int ui_font_px(uint8_t font);

/*
 * 适配层需要实现的能力。设备端补齐这四个函数即可跑起来：
 *   flush     把 display list 刷到墨水屏（整屏或局部）
 *   fetch     从云端属性取最新状态，填进 board_model_t
 *   upload    把按键期间的录音送去云端识别
 *   sleep     进入深度睡眠，由 RTC 或按键中断唤醒
 */
typedef struct {
    /* full_refresh=1 整屏刷；=0 只刷差异区域。黑白屏翻页整刷，时钟跳分钟走局部。 */
    int (*flush)(const display_list_t *dl, int full_refresh);
    int (*fetch)(board_model_t *out);
    /* 录音上传，答案写进 answer（UTF-8），返回答案行数或负值表示失败。 */
    int (*upload)(const int16_t *pcm, int samples, char *answer, int answer_cap);
    void (*sleep)(uint32_t ms);
} hal_t;

#endif /* HAL_H */
