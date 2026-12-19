/*
 * test_state.c — 状态机断言测试
 *
 * 不用测试框架，返回非零即失败。跑法：make test
 */

#include <stdio.h>
#include <string.h>

#include "state_machine.h"

static int failures = 0;

#define CHECK(cond, msg)                                        \
    do {                                                        \
        if (!(cond)) {                                          \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, msg); \
            failures++;                                         \
        }                                                       \
    } while (0)

static void make_healthy(board_model_t *m)
{
    memset(m, 0, sizeof(*m));
    m->hour = 14;
    m->minute = 7;
    m->month = 12;
    m->day = 19;
    strcpy(m->weekday, "周五");
    strcpy(m->note, "14:00 发布");
    m->alarm_lamp = -1;
    m->lamps[0].state = LAMP_OK;
    strcpy(m->lamps[0].name, "代码仓库");
}

int main(void)
{
    sm_t sm;
    board_model_t model;

    /* 初始状态 */
    sm_init(&sm);
    CHECK(sm.screen == SCREEN_AMBIENT, "初始应为常驻页");
    CHECK(sm.alarm_lamp == NO_ALARM, "初始应无告警");

    /* 数据到达且无告警：停留在常驻 */
    make_healthy(&model);
    CHECK(sm_dispatch(&sm, EV_DATA_UPDATE, &model) == SCREEN_AMBIENT, "健康数据不应翻页");

    /* 出现告警：翻到告警页 */
    model.alarm_lamp = 0;
    sm_set_clock(&sm, 15, 42);
    CHECK(sm_dispatch(&sm, EV_DATA_UPDATE, &model) == SCREEN_ALERT, "告警应翻页");
    CHECK(sm.alarm_lamp == 0, "应记住告警灯位");

    /* 短按静音：回常驻，且两小时内 tick 不再翻页 */
    CHECK(sm_dispatch(&sm, EV_KEY_SHORT, &model) == SCREEN_AMBIENT, "短按应回常驻");
    CHECK(sm_is_muted(&sm), "短按应静音");
    sm_set_clock(&sm, 16, 0);
    CHECK(sm_dispatch(&sm, EV_TICK, &model) == SCREEN_AMBIENT, "静音期内不应翻页");

    /* 静音到期：告警重新亮起 */
    sm_set_clock(&sm, 17, 45);
    CHECK(sm_dispatch(&sm, EV_TICK, &model) == SCREEN_ALERT, "静音到期应重新告警");

    /* 长按强制回常驻 */
    CHECK(sm_dispatch(&sm, EV_KEY_LONG, &model) == SCREEN_AMBIENT, "长按应回常驻");

    /* 告警解除 */
    model.alarm_lamp = -1;
    CHECK(sm_dispatch(&sm, EV_DATA_UPDATE, &model) == SCREEN_AMBIENT, "告警解除应回常驻");
    CHECK(sm.alarm_lamp == NO_ALARM, "应清除告警灯位");

    /* 短按进入问答，答案到达后停留在问答页 */
    CHECK(sm_dispatch(&sm, EV_KEY_SHORT, &model) == SCREEN_ANSWER, "短按应进入问答");
    CHECK(sm_dispatch(&sm, EV_ANSWER_READY, &model) == SCREEN_ANSWER, "答案到达应停留在问答页");
    CHECK(sm_dispatch(&sm, EV_KEY_SHORT, &model) == SCREEN_AMBIENT, "问答页短按应返回");

    /* 早报每天只出一次 */
    sm_init(&sm);
    CHECK(sm_dispatch(&sm, EV_DAILY_WAKE, &model) == SCREEN_DAILY, "首次唤醒应出早报");
    sm.screen = SCREEN_AMBIENT;
    sm.daily_done_day = 19;
    CHECK(sm_dispatch(&sm, EV_DAILY_WAKE, &model) == SCREEN_AMBIENT, "同日不应重复出早报");

    if (failures == 0) {
        printf("全部通过\n");
        return 0;
    }
    printf("失败 %d 项\n", failures);
    return 1;
}
