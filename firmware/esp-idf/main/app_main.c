/*
 * app_main.c — 值班牌主循环
 *
 * 这一版跑通的链路是本地闭环：
 *   RTC 读时间 -> 状态机决定显示哪一屏 -> 版式算坐标 -> 1bpp 帧 -> 刷屏
 *
 * 云端还没接。接的位置只有两处，都用 TODO 标了：
 *   1. 灯位数据从哪来（现在是示例值）
 *   2. 按住说话之后答案从哪来（现在只看得到「稍等」）
 * 这两处填完之后，屏上的东西才是真的。
 */

#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"

#include "epd_frame.h"
#include "font.h"
#include "note4_board.h"
#include "state_machine.h"
#include "ui_layout.h"

static const char *TAG = "oncall";

#define TICK_MS 50
#define LONG_PRESS_MS 3000

static uint8_t s_frame[EPD_FRAME_BYTES];
static uint8_t s_prev[EPD_FRAME_BYTES];
static draw_op_t s_ops[64];
static sm_t s_sm;
static board_model_t s_model;
static bool s_dirty_full = true;

static const char *WEEKDAY_CN[7] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};

/* 示例数据：等云端接进来之后这里换成 Douya DP 下发的内容 */
static void model_seed(board_model_t *m)
{
    memset(m, 0, sizeof(*m));
    m->alarm_lamp = -1;

    strcpy(m->note, "14:00 发布");

    const char *names[BOARD_LAMPS] = {"代码仓库", "内网镜像", "云主机", "备份"};
    for (int i = 0; i < BOARD_LAMPS; ++i) {
        strcpy(m->lamps[i].name, names[i]);
        m->lamps[i].state = LAMP_OK;
        m->lamps[i].metric = 0;
    }
    strcpy(m->lamps[0].unit, "个");
    strcpy(m->lamps[1].unit, "天");
    strcpy(m->lamps[2].unit, "%");
    strcpy(m->lamps[3].unit, "天");
}

static void model_apply_time(board_model_t *m, const note4_time_t *t)
{
    m->hour = t->hour;
    m->minute = t->minute;
    m->month = t->month;
    m->day = t->day;
    if (t->weekday < 7) {
        strncpy(m->weekday, WEEKDAY_CN[t->weekday], sizeof(m->weekday) - 1);
    }
}

static void paint(void)
{
    display_list_t dl;
    int x = 0, y = 0, w = 0, h = 0;

    dl_init(&dl, s_ops, 64);
    switch (s_sm.screen) {
    case SCREEN_ALERT:
        ui_layout_alert(&s_model, &dl);
        break;
    case SCREEN_ANSWER:
        ui_layout_answer(&s_model, &dl);
        break;
    case SCREEN_DAILY:
        ui_layout_daily(&s_model, &dl);
        break;
    case SCREEN_AMBIENT:
    default:
        ui_layout_ambient(&s_model, &dl);
        break;
    }

    epd_frame_clear(s_frame);
    epd_frame_render(&dl, s_frame, font_draw_to_frame, s_frame);

    if (s_dirty_full) {
        note4_epd_refresh(s_frame, 1, 0, 0, 0, 0);
        memcpy(s_prev, s_frame, sizeof(s_frame));
        s_dirty_full = false;
        ESP_LOGI(TAG, "全刷（%d 条指令）", dl.count);
        return;
    }

    if (epd_frame_diff(s_prev, s_frame, &x, &y, &w, &h)) {
        /* 局刷必须建立在一次成功全刷之上；翻页时由 s_dirty_full 保证 */
        note4_epd_refresh(s_frame, 0, x, y, w, h);
        memcpy(s_prev, s_frame, sizeof(s_frame));
        ESP_LOGI(TAG, "局刷 %dx%d @ (%d,%d)", w, h, x, y);
    }
}

static void on_confirm_short(void)
{
    /* TODO: 这里开始录音并上传，拿到答案后填 s_model.answer[] 和 answer_lines。
     * 在答案回来之前先显示一个占位，别让人以为按键没反应。 */
    strcpy(s_model.question, "在听…");
    strcpy(s_model.answer[0], "稍等");
    s_model.answer_lines = 1;
    sm_dispatch(&s_sm, EV_KEY_SHORT, &s_model);
    s_dirty_full = true;
    paint();
}

void app_main(void)
{
    ESP_LOGI(TAG, "值班牌启动");

    if (note4_board_init() != 0) {
        ESP_LOGE(TAG, "板级初始化失败");
    }

    model_seed(&s_model);
    sm_init(&s_sm);

    note4_time_t t = note4_rtc_read();
    if (t.valid) {
        model_apply_time(&s_model, &t);
    } else {
        ESP_LOGW(TAG, "RTC 时间无效，屏上先显示 00:00");
        s_model.hour = 0;
        s_model.minute = 0;
        snprintf(s_model.weekday, sizeof s_model.weekday, "%s", "未校时");
    }

    /* 开机整屏刷一次，建立局刷基准 */
    s_dirty_full = true;
    paint();

    uint32_t press_ms = 0;
    uint8_t last_min = 0xFF;
    uint8_t last_hour = 0xFF;

    while (true) {
        note4_key_t key = note4_key_poll();

        if (key == KEY_CONFIRM) {
            if (press_ms == 0) {
                press_ms = 1; /* 起按 */
            } else if (press_ms < LONG_PRESS_MS && press_ms + TICK_MS >= LONG_PRESS_MS) {
                /* 长按满三秒：不管在哪一屏都回常驻页 */
                sm_dispatch(&s_sm, EV_KEY_LONG, &s_model);
                s_dirty_full = true;
                paint();
            } else if (press_ms < LONG_PRESS_MS) {
                press_ms += TICK_MS;
            }
        } else if (press_ms != 0) {
            /* 松开：没到长按阈值就按短按处理 */
            if (press_ms < LONG_PRESS_MS) {
                on_confirm_short();
            }
            press_ms = 0;
        }

        note4_time_t now = note4_rtc_read();
        if (now.valid && (now.minute != last_min || now.hour != last_hour)) {
            last_min = now.minute;
            last_hour = now.hour;
            model_apply_time(&s_model, &now);
            sm_dispatch(&s_sm, EV_TICK, &s_model);
            paint();
        }

        vTaskDelay(pdMS_TO_TICKS(TICK_MS));
    }
}
