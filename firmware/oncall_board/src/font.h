/*
 * font.h — 设备侧中文字模渲染
 *
 * 字模是构建期生成的 GB2312 一级字子集（tools/mkfont.py），3852 字，
 * 12px / 24px 两档点阵，48px 由 24px 双倍放大得到，72px 只含告警页用字。
 *
 * 所有绘制都落到 LSB-first 的 1bpp 帧（见 ui_frame.h），1 = 黑。
 */

#ifndef FONT_H
#define FONT_H

#include <stdint.h>

/* 字号档位 */
#define FONT_S 0  /* 12 px，标签与小字 */
#define FONT_M 1  /* 24 px，正文 */
#define FONT_L 2  /* 24 px ×2，告警标题等中文大字 */
#define FONT_XL 3 /* 72 px，只在极少数标题用 */
#define FONT_N 4  /* 48 px 真字模，只含数字与符号（时间、百分比） */

void font_draw(uint8_t *fb, const char *text, int x, int y, uint8_t font, int black);

/* 单字符步进宽度（西文半角取半格） */
int font_advance(uint32_t codepoint, uint8_t font);

/* 整串像素宽度，用于居中与右对齐 */
int font_text_width(const char *text, uint8_t font);

/* 该字号的行高（像素） */
int font_line_height(uint8_t font);

#endif /* FONT_H */
