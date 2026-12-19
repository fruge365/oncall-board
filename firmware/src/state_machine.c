/*
 * state_machine.c — 转场规则
 */

#include <stddef.h>

#include "state_machine.h"

void sm_init(sm_t *sm)
{
    sm->screen = SCREEN_AMBIENT;
    sm->now_min = 0;
    sm->mute_until = 0;
    sm->alarm_lamp = NO_ALARM;
    sm->alarm_since_min = 0;
    sm->daily_done_day = 0;
    sm->muted = 0;
}

void sm_set_clock(sm_t *sm, uint8_t hour, uint8_t minute)
{
    sm->now_min = (uint32_t)hour * 60u + (uint32_t)minute;
}

int sm_is_muted(const sm_t *sm)
{
    return sm->muted;
}

static void expire_mute(sm_t *sm)
{
    if (sm->muted && sm->now_min >= sm->mute_until) {
        sm->muted = 0;
    }
}

screen_t sm_dispatch(sm_t *sm, event_t event, const board_model_t *model)
{
    if (sm == NULL) {
        return SCREEN_AMBIENT;
    }

    expire_mute(sm);

    switch (event) {
    case EV_TICK:
        /* 静音到期后，未确认的告警重新亮起 */
        if (sm->alarm_lamp != NO_ALARM && !sm->muted && sm->screen == SCREEN_AMBIENT) {
            sm->screen = SCREEN_ALERT;
        }
        break;

    case EV_DATA_UPDATE:
        if (model != NULL && model->alarm_lamp >= 0) {
            if (sm->alarm_lamp == NO_ALARM) {
                sm->alarm_lamp = (uint8_t)model->alarm_lamp;
                sm->alarm_since_min = (uint8_t)(sm->now_min % 60);
            }
            if (!sm->muted && sm->screen != SCREEN_ANSWER && sm->screen != SCREEN_DAILY) {
                sm->screen = SCREEN_ALERT;
            }
        } else {
            /* 告警解除，回常驻 */
            sm->alarm_lamp = NO_ALARM;
            if (sm->screen == SCREEN_ALERT) {
                sm->screen = SCREEN_AMBIENT;
            }
        }
        break;

    case EV_KEY_SHORT:
        switch (sm->screen) {
        case SCREEN_ALERT:
            sm->muted = 1;
            sm->mute_until = sm->now_min + MUTE_MINUTES;
            sm->screen = SCREEN_AMBIENT;
            break;
        case SCREEN_ANSWER:
        case SCREEN_DAILY:
            sm->screen = SCREEN_AMBIENT;
            break;
        case SCREEN_AMBIENT:
        default:
            /* 进入聆听，等云端回答案 */
            sm->screen = SCREEN_ANSWER;
            break;
        }
        break;

    case EV_KEY_LONG:
        sm->screen = SCREEN_AMBIENT;
        break;

    case EV_ANSWER_READY:
        sm->screen = SCREEN_ANSWER;
        break;

    case EV_DAILY_WAKE:
        if (sm->screen == SCREEN_AMBIENT && sm->daily_done_day == 0) {
            sm->screen = SCREEN_DAILY;
        }
        break;

    default:
        break;
    }

    return sm->screen;
}
