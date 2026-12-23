/*
 * font.h — 设备侧字模渲染
 *
 * 字模是构建期生成的子集（tools/mkfont.py），只包含界面出现过的字。
 * 西文按半角宽度画，中文按全角，和 text_px_width 的估算口径一致——
 * 两边不一致的话，文字会超出算好的位置而不自知。
 */

#ifndef FONT_H
#define FONT_H

#include <stdint.h>

/* 签名与 epd_text_fn 一致，可直接传给 epd_frame_render。frame 传帧缓冲指针。 */
void font_draw_to_frame(const char *text, int x, int y, uint8_t font,
                        int invert, void *frame);

/* 单个字符的显示宽度，用于手工排一些不对齐的位置 */
int font_advance(uint32_t codepoint, uint8_t font);

#endif /* FONT_H */
