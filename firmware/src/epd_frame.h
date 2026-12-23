/*
 * epd_frame.h — display list 到 1bpp 帧缓冲
 *
 * NOTE4 的黑白屏由 SSD2683 驱动，1 位帧固定 15000 字节：
 *   400 / 8 = 50 字节一行，300 行；
 *   行优先，高位在前（x=0 对应 bit7）；
 *   0 表示黑，1 表示白。
 *
 * 注意这里的极性与应用层相反：ui_layout 里 1 表示黑。
 * 极性转换只发生在这一层，上层不用关心屏的寄存器约定。
 */

#ifndef EPD_FRAME_H
#define EPD_FRAME_H

#include <stdint.h>

#include "hal.h"

#define EPD_W 400
#define EPD_H 300
#define EPD_STRIDE (EPD_W / 8)
#define EPD_FRAME_BYTES (EPD_STRIDE * EPD_H) /* 15000 */

/* 文字由设备侧字模完成；回调为空时跳过文字，只画框与符号。 */
typedef void (*epd_text_fn)(const char *text, int x, int y, uint8_t font,
                            int invert, void *user);

void epd_frame_clear(uint8_t *fb);
void epd_frame_pixel(uint8_t *fb, int x, int y, int black);
void epd_frame_rect(uint8_t *fb, int x, int y, int w, int h, int black);
void epd_frame_render(const display_list_t *dl, uint8_t *fb,
                      epd_text_fn text_fn, void *user);

/*
 * 找出两帧的差异包围盒，用于局刷。
 * 返回 1 表示有差异，0 表示完全相同。局刷前必须已成功全刷过一次。
 */
int epd_frame_diff(const uint8_t *prev, const uint8_t *cur,
                   int *x, int *y, int *w, int *h);

/*
 * 把整帧里 (x,y,w,h) 这块抠成紧密位图，供局刷用。
 * 屏的局刷接口要的是「w 像素宽、h 行、每行从新字节开始」的独立位图，
 * 不能直接传整帧指针——整帧每行 50 字节，行首偏移对不上就会错位。
 * 目标缓冲需要 ((w+7)/8)*h 字节。返回写入字节数，参数非法返回 -1。
 */
int epd_frame_crop(const uint8_t *fb, int x, int y, int w, int h,
                   uint8_t *dst, int dst_size);

#endif /* EPD_FRAME_H */
