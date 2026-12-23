/*
 * ui_frame.h — 400x300 单色帧缓冲绘制原语
 *
 * 与 TuyaOpen 的 SSD2683 驱动约定一致：
 *   400/8 = 50 字节一行，300 行，共 15000 字节；
 *   行优先，低位在前（x=0 对应 bit0）——这是 TuyaOpen SSD2683 驱动
 *   __epd_fb_convert 的输入约定，它内部再 reverse 成面板的 MSB-first；
 *   1 = 白，0 = 黑（blank 帧 memset 为 0xFF）。
 *
 * 驱动内部自己做「新帧 vs 上一帧」的 diff 局刷，所以这里只负责把
 * 整帧画满，不用关心局刷窗口。
 */

#ifndef UI_FRAME_H
#define UI_FRAME_H

#include <stdint.h>

#define UI_W 400
#define UI_H 300
#define UI_STRIDE (UI_W / 8)
#define UI_FRAME_BYTES (UI_STRIDE * UI_H)

/* black=1 画黑，black=0 画白 */
void ui_clear(uint8_t *fb, int white);
void ui_pixel(uint8_t *fb, int x, int y, int black);
void ui_hline(uint8_t *fb, int x, int y, int w, int black);
void ui_vline(uint8_t *fb, int x, int y, int h, int black);
void ui_rect(uint8_t *fb, int x, int y, int w, int h, int black);
void ui_fill_rect(uint8_t *fb, int x, int y, int w, int h, int black);
void ui_circle(uint8_t *fb, int cx, int cy, int r, int black, int fill);

/* 5x7 点阵，支持 ASCII 32..126；scale 为整数放大倍数 */
void ui_text(uint8_t *fb, int x, int y, const char *s, int scale, int black);
int ui_text_width(const char *s, int scale);
int ui_text_height(int scale);

#endif /* UI_FRAME_H */
