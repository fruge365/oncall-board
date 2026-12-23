/*
 * note4_board.h — NOTE4 黑白 DevKit 的板级接口
 *
 * 引脚和屏型号来自 ZECTRIX 官方开发指南（NOTE4 DevKit，PCB V1.0）：
 *   屏：4.2" 400x300 黑白，SSD2683，1bpp 全刷/局刷，4bpp 16 灰阶全屏
 *   EPD：电源 GPIO6，BUSY 8，RST 9，DC 10，CS 11，SCK 12，MOSI 13
 *   按键：确认 GPIO0，下/电源 GPIO18，上 GPIO39（均低有效）
 *   电源锁存：GPIO17（电池供电时固件必须保持电平，否则会掉电）
 *   RTC：PCF8563，I2C SDA 47 / SCL 48，地址 0x51
 */

#ifndef NOTE4_BOARD_H
#define NOTE4_BOARD_H

#include <stdbool.h>
#include <stdint.h>

typedef enum {
    KEY_NONE = 0,
    KEY_CONFIRM,  /* 正面圆键，GPIO0 */
    KEY_UP,       /* 侧面键，GPIO39 */
    KEY_DOWN      /* 侧面键，GPIO18 */
} note4_key_t;

typedef struct {
    uint8_t hour;
    uint8_t minute;
    uint8_t month;
    uint8_t day;
    uint8_t weekday; /* 0=周日 */
    bool valid;
} note4_time_t;

int note4_board_init(void);

/* 电源锁存：深睡前拉低会断电，唤醒后必须重新拉高 */
void note4_power_hold(bool on);

/* 读一次按键，返回按下的事件；短按/长按由调用方计时判定 */
note4_key_t note4_key_poll(void);

/* 从 PCF8563 读时间。RTC 没电池或没走过时 valid=false */
note4_time_t note4_rtc_read(void);

/* 刷屏：full=1 整屏刷，full=0 只刷 rect 区域（前提是此前成功全刷过一次） */
int note4_epd_refresh(const uint8_t *frame_1bpp, int full,
                      int x, int y, int w, int h);

/* 屏是否真的接上了（驱动组件缺失时为 false，此时只打日志不刷屏） */
bool note4_epd_ready(void);

#endif /* NOTE4_BOARD_H */
