/*
 * state_machine.h — 屏幕状态机
 *
 * 四个屏幕：常驻、告警、问答、早报。转场条件集中在这里，
 * 不允许出现“无来源的状态变化”。
 */

#ifndef STATE_MACHINE_H
#define STATE_MACHINE_H

#include <stdint.h>
#include "board_types.h"

typedef enum {
    SCREEN_AMBIENT = 0,
    SCREEN_ALERT = 1,
    SCREEN_ANSWER = 2,
    SCREEN_DAILY = 3
} screen_t;

typedef enum {
    EV_TICK = 0,        /* 分钟推进 */
    EV_KEY_SHORT = 1,   /* 短按确认键 */
    EV_KEY_LONG = 2,    /* 长按三秒，强制回常驻 */
    EV_DATA_UPDATE = 3, /* 云端属性到达 */
    EV_ANSWER_READY = 4,
    EV_DAILY_WAKE = 5   /* 每天第一次整点唤醒 */
} event_t;

#define MUTE_MINUTES 120
#define NO_ALARM 0xFF

typedef struct {
    screen_t screen;
    uint32_t now_min;       /* 当日分钟数 0..1439 */
    uint32_t mute_until;    /* 静音截止分钟，0 表示未静音 */
    uint8_t alarm_lamp;     /* NO_ALARM 表示无告警 */
    uint8_t alarm_since_min;
    uint8_t daily_done_day; /* 已出过早报的日期 1..31，0 表示今天还没出 */
    uint8_t muted;
} sm_t;

void sm_init(sm_t *sm);
screen_t sm_dispatch(sm_t *sm, event_t event, const board_model_t *model);
int sm_is_muted(const sm_t *sm);
void sm_set_clock(sm_t *sm, uint8_t hour, uint8_t minute);

#endif /* STATE_MACHINE_H */
