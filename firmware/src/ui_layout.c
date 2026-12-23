/*
 * ui_layout.c — 400x300 版式计算
 *
 * 坐标全部写死在这里，不散落在各处。改版式只改这个文件，
 * 改完跑 make preview 出三张图核对。
 */

#include <stdio.h>
#include <string.h>

#include "ui_layout.h"

#define MARGIN 16
#define GUTTER 97

static int push_simple(display_list_t *dl, op_kind_t kind, int x, int y, int w, int h, int invert)
{
    draw_op_t op;
    memset(&op, 0, sizeof(op));
    op.kind = kind;
    op.x = (int16_t)x;
    op.y = (int16_t)y;
    op.w = (int16_t)w;
    op.h = (int16_t)h;
    op.invert = (uint8_t)(invert ? 1 : 0);
    return dl_push(dl, &op);
}

static int push_text(display_list_t *dl, const char *text, int x, int y, uint8_t font, int invert)
{
    draw_op_t op;
    if (text == NULL || text[0] == '\0') {
        return 0;
    }
    memset(&op, 0, sizeof(op));
    op.kind = OP_TEXT;
    op.x = (int16_t)x;
    op.y = (int16_t)y;
    op.w = (int16_t)text_px_width(text, font);
    op.h = (int16_t)ui_font_px(font);
    op.font = font;
    op.invert = (uint8_t)(invert ? 1 : 0);
    snprintf(op.text, sizeof(op.text), "%s", text);
    return dl_push(dl, &op);
}

static int push_symbol(display_list_t *dl, lamp_state_t state, int x, int y, int size, int invert)
{
    draw_op_t op;
    memset(&op, 0, sizeof(op));
    op.kind = OP_SYMBOL;
    op.x = (int16_t)x;
    op.y = (int16_t)y;
    op.w = (int16_t)size;
    op.h = (int16_t)size;
    op.symbol = (uint8_t)state;
    op.invert = (uint8_t)(invert ? 1 : 0);
    return dl_push(dl, &op);
}

int ui_layout_ambient(const board_model_t *model, display_list_t *dl)
{
    char buf[BOARD_LINE_MAX];
    int i;

    push_simple(dl, OP_CLEAR, 0, 0, BOARD_W, BOARD_H, 0);

    snprintf(buf, sizeof(buf), "%02u:%02u", (unsigned)model->hour, (unsigned)model->minute);
    push_text(dl, buf, MARGIN, 12, FONT_L, 0);

    snprintf(buf, sizeof(buf), "%02u/%02u %s", (unsigned)model->month,
             (unsigned)model->day, model->weekday);
    push_text(dl, buf, MARGIN, 66, FONT_S, 0);

    if (model->note[0] != '\0') {
        push_text(dl, model->note, MARGIN, 90, FONT_M, 0);
    }

    push_simple(dl, OP_HLINE, MARGIN, 128, BOARD_W - 2 * MARGIN, 1, 0);

    for (i = 0; i < BOARD_LAMPS; ++i) {
        const lamp_t *lamp = &model->lamps[i];
        int x = MARGIN + i * GUTTER;
        int metric_x = x;
        int unit_w;

        push_symbol(dl, lamp->state, x, 142, 24, 0);
        push_text(dl, lamp->name, x, 172, FONT_S, 0);

        snprintf(buf, sizeof(buf), "%d", (int)lamp->metric);
        push_text(dl, buf, metric_x, 190, FONT_M, 0);

        unit_w = text_px_width(buf, FONT_M);
        if (lamp->unit[0] != '\0') {
            /* 单位贴数字右缘：半角字模本身带左侧留白，+2 会显得隔了一条河 */
            push_text(dl, lamp->unit, metric_x + unit_w - 2, 202, FONT_S, 0);
        }
    }

    push_simple(dl, OP_HLINE, MARGIN, 250, BOARD_W - 2 * MARGIN, 1, 0);
    push_text(dl, "按住正面键 · 问一句", MARGIN, 262, FONT_S, 0);

    return dl->overflow ? -1 : 0;
}

int ui_layout_alert(const board_model_t *model, display_list_t *dl)
{
    char buf[BOARD_LINE_MAX];
    const char *name = "服务";
    const char *reason = "连续三次采集失败";
    int idx = model->alarm_lamp;

    if (idx >= 0 && idx < BOARD_LAMPS) {
        name = model->lamps[idx].name;
    }

    push_simple(dl, OP_FILL, 0, 0, BOARD_W, BOARD_H, 1);

    push_text(dl, "失联", 20, 18, FONT_XL, 1);
    push_text(dl, name, 20, 104, FONT_L, 1);
    push_text(dl, reason, 20, 166, FONT_M, 1);

    snprintf(buf, sizeof(buf), "%s 起", model->alarm_since);
    push_text(dl, buf, 20, 200, FONT_S, 1);

    push_text(dl, "按确认键静音 2 小时", 20, 262, FONT_S, 1);

    return dl->overflow ? -1 : 0;
}

static int layout_lines(const board_model_t *model, display_list_t *dl, const char *title)
{
    int i;

    push_simple(dl, OP_CLEAR, 0, 0, BOARD_W, BOARD_H, 0);

    if (title != NULL && title[0] != '\0') {
        push_text(dl, title, MARGIN, 10, FONT_S, 0);
    } else if (model->question[0] != '\0') {
        push_text(dl, model->question, MARGIN, 10, FONT_S, 0);
    }

    for (i = 0; i < BOARD_ANSWER_LINES; ++i) {
        if (i >= (int)model->answer_lines) {
            break;
        }
        push_text(dl, model->answer[i], MARGIN, 54 + i * 46, FONT_M, 0);
    }

    push_simple(dl, OP_HLINE, MARGIN, 250, BOARD_W - 2 * MARGIN, 1, 0);
    push_text(dl, "按确认键返回", MARGIN, 262, FONT_S, 0);

    return dl->overflow ? -1 : 0;
}

int ui_layout_answer(const board_model_t *model, display_list_t *dl)
{
    return layout_lines(model, dl, NULL);
}

int ui_layout_daily(const board_model_t *model, display_list_t *dl)
{
    return layout_lines(model, dl, "夜班报告");
}
