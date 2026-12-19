/*
 * ui_core.c — 绘制指令队列与文本宽度估算
 *
 * 这些函数与具体屏幕无关，适配层和预览工具都依赖它们。
 */

#include <string.h>

#include "hal.h"
#include "ui_layout.h"

int ui_font_px(uint8_t font)
{
    switch (font) {
    case FONT_S:  return 12;
    case FONT_M:  return 24;
    case FONT_L:  return 48;
    case FONT_XL: return 72;
    default:      return 12;
    }
}

void dl_init(display_list_t *dl, draw_op_t *storage, int cap)
{
    if (dl == NULL) {
        return;
    }
    dl->ops = storage;
    dl->cap = cap;
    dl->count = 0;
    dl->overflow = 0;
}

int dl_push(display_list_t *dl, const draw_op_t *op)
{
    if (dl == NULL || op == NULL || dl->ops == NULL) {
        return -1;
    }
    if (dl->count >= dl->cap) {
        dl->overflow = 1;
        return -1;
    }
    dl->ops[dl->count] = *op;
    dl->count++;
    return 0;
}

int text_px_width(const char *text, uint8_t font)
{
    int unit;
    double cells = 0.0;

    if (text == NULL) {
        return 0;
    }
    unit = ui_font_px(font);

    for (const unsigned char *p = (const unsigned char *)text; *p != '\0'; ++p) {
        if ((*p & 0xC0) == 0x80) {
            continue; /* UTF-8 续字节，跳过 */
        }
        cells += (*p < 0x80) ? 0.5 : 1.0;
    }

    return (int)(cells * unit + 0.5);
}
