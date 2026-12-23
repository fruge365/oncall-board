/*
 * tuya_app_main.c — 值班牌（OnCall Board）设备端入口
 *
 * 页面状态机：
 *   常驻页 <-> 告警页（上下键）
 *   按住确认键 -> 屏反白「在听」；松开 -> 留 1.5 秒再翻答案
 *
 * 说明：
 * 1. 墨水屏整屏刷新一到两秒，按下与松开常落在同一帧里，所以「在听」这帧
 *    靠延时出答案保证可见。
 * 2. 松开判定用单击事件（button_repeat_valid_time=0，不做双击），不在
 *    PRESS_UP 里处理，避免事件层在按下/抬起抖动时反复回调。
 * 3. 指示灯暂未接入：tdl_led 调用会触发设备重启，待单独排查后再加。
 */

#include <stdio.h>
#include <string.h>

#include "board_com_api.h"
#include "font.h"
#include "oncall_ui.h"
#include "tal_api.h"
#include "tdl_button_manage.h"
#include "tdl_display_manage.h"
#include "tkl_output.h"
#include "tuya_authorize.h"
#include "ui_frame.h"

/* 名字来自 Kconfig：显示设备 DISPLAY_NAME 默认 "display" */
static char sg_disp_name[] = "display";

/* 一帧 15000 字节，常驻静态区，避免反复分配 */
static uint8_t sg_fb[UI_FRAME_BYTES];

typedef enum {
    PAGE_HOME = 0,
    PAGE_ALERT = 1,
    PAGE_ANSWER = 2,
} page_t;

/* 演示数据：四个灯位对应方案里要盯的四类目标。
 * 右侧按方案表 1 的口径只放「一个数字」，短语放到问答页去解释。 */
static const oncall_lamp_t sg_lamps[] = {
    {ONCALL_SYM_OK, "代码仓库", "3"},
    {ONCALL_SYM_WARN, "内网镜像", "2h"},
    {ONCALL_SYM_DOWN, "云主机", "14:02"},
    {ONCALL_SYM_UNKNOWN, "备份任务", "--"},
};

/* 演示答案：对齐方案表 3。按一次确认键在 A1（汇总）与 A2（磁盘）之间轮换，
 * 两种版式都能在屏上看到：一种纯文字行，一种大数字 + 注解。 */
static const char *const sg_ans_a1[]  = {"备份正常", "镜像滞后 1 项", "磁盘 12%"};
static const char *const sg_ans_a2[]  = {"约 6 天", " 按当前增速", NULL};
static volatile int      sg_answer_no = -1; /* -1 让第一次按键落到 A1 */

/* 按键回调只改标志，绘制统一放在主循环 */
static volatile int      sg_dirty     = 1;
static volatile int      sg_page      = PAGE_HOME;
static volatile int      sg_listening = 0;
static volatile uint32_t sg_answer_at = 0;
static volatile uint32_t sg_back_at   = 0; /* 答案页停多久自动回常驻页 */

static uint32_t now_ms(void)
{
    return (uint32_t)tal_system_get_millisecond();
}

static void button_cb(char *name, TDL_BUTTON_TOUCH_EVENT_E event, void *argc)
{
    (void)argc;

    if (name == NULL) {
        return;
    }

    if (strcmp(name, "button1") == 0) {
        if (event == TDL_BUTTON_PRESS_DOWN) {
            /* 按下即在听；即使马上松手，这一帧也会因为下面的延时被看到 */
            sg_listening = 1;
            sg_answer_at = 0;
            sg_answer_no = (sg_answer_no + 1) % 2;
            sg_dirty     = 1;
        } else if (event == TDL_BUTTON_PRESS_SINGLE_CLICK && sg_listening) {
            /* 松开：先停在「在听」，1.5 秒后再翻答案 */
            sg_answer_at = now_ms() + 1500;
        }
        return;
    }

    /* 上下键：常驻页与告警页之间翻 */
    if (event == TDL_BUTTON_PRESS_DOWN &&
        (strcmp(name, "button2") == 0 || strcmp(name, "button3") == 0)) {
        sg_listening = 0;
        sg_answer_at = 0;
        sg_back_at   = 0;
        sg_page      = (sg_page == PAGE_HOME) ? PAGE_ALERT : PAGE_HOME;
        sg_dirty     = 1;
    }
}

static OPERATE_RET flush_frame(TDL_DISP_HANDLE_T disp)
{
    TDL_DISP_FRAME_BUFF_T buf = {0};
    buf.type                  = DISP_FB_TP_SRAM;
    buf.fmt                   = TUYA_PIXEL_FMT_MONOCHROME;
    buf.x_start               = 0;
    buf.y_start               = 0;
    buf.width                 = UI_W;
    buf.height                = UI_H;
    buf.len                   = UI_FRAME_BYTES;
    buf.frame                 = sg_fb;

    return tdl_disp_dev_flush(disp, &buf);
}

static void draw_current_page(void)
{
    if (sg_listening) {
        oncall_ui_listen(sg_fb);
        return;
    }

    switch (sg_page) {
    case PAGE_ALERT:
        oncall_ui_alert(sg_fb, "云主机 失联", "14:02 起 连续三次采集失败", "按确认键静音两小时");
        break;

    case PAGE_ANSWER:
        if (sg_answer_no == 0) {
            oncall_ui_answer(sg_fb, "现在什么情况", NULL, -1, sg_ans_a1, 3);
        } else {
            oncall_ui_answer(sg_fb, "磁盘还剩多少", "12%", 12, sg_ans_a2, 2);
        }
        break;

    case PAGE_HOME:
    default:
        oncall_ui_home(sg_fb, "09:41", "12-23 周三", "今日 14:00 发布窗口", sg_lamps,
                       (int)(sizeof(sg_lamps) / sizeof(sg_lamps[0])));
        break;
    }
}

/* 日志走明文：tkl_log_output 是 TuyaOS 的二进制编码，串口里读不出内容，
 * 排查授权码 / 联网 / AI 事件时完全看不到东西。改成直接写 UART0。 */
static void app_uart_puts(const char *s)
{
    if (s == NULL) {
        return;
    }
    tal_uart_write(TUYA_UART_NUM_0, (const uint8_t *)s, strlen(s));
}

static void app_log_output(const char *str)
{
    app_uart_puts(str);
}

static void user_main(void)
{
    tal_log_init(TAL_LOG_LEVEL_DEBUG, 1024, (TAL_LOG_OUTPUT_CB)app_log_output);

    /* 顺序照官方 tuya_t5_pocket_ai：kv 必须最先，authorize 读的是 kv 里的分区；
     * 之前跳过 kv 直接 authorize_init，设备进了无限重启循环。 */
    tal_kv_init(&(tal_kv_cfg_t){
        .seed = "vmlkasdh93dlvlcy",
        .key  = "dflfuap134ddlduq",
    });
    tal_sw_timer_init();
    tal_workq_init();
    tal_time_service_init();

    /* 裸写一段，确认串口能不能把应用日志送出来 */
    app_uart_puts("\r\n[oncall] boot\r\n");

    /* 板级自己知道屏和按键接在哪几根脚上，这里不用点名任何引脚 */
    board_register_hardware();

    /* 探这块定制板出厂有没有烧 TuyaOpen 授权码：读到 UUID 才能连涂鸦云，
     * 语音问答也才有得做。 */
    tuya_authorize_init();
    tuya_iot_license_t license = {0};
    OPERATE_RET        lrt     = tuya_authorize_read(&license);

    char msg[160];
    snprintf(msg, sizeof(msg), "[oncall] auth rt=%d uuid=%s\r\n", lrt,
             (lrt == OPRT_OK && license.uuid != NULL) ? license.uuid : "(none)");
    app_uart_puts(msg);

    TDL_DISP_HANDLE_T disp = tdl_disp_find_dev(sg_disp_name);
    if (disp == NULL) {
        PR_ERR("display device [%s] not registered", sg_disp_name);
        return;
    }

    OPERATE_RET rt = tdl_disp_dev_open(disp);
    if (rt != OPRT_OK) {
        PR_ERR("open display failed, rt=%d", rt);
        return;
    }

    /* 授权结果直接上屏停 5 秒：串口被协处理器占着，看不到应用日志，
     * 屏幕是唯一能确认「这块板能不能连涂鸦云」的通道。 */
    if (lrt == OPRT_OK && license.uuid != NULL) {
        oncall_ui_boot(sg_fb, "已授权", "可连涂鸦云", license.uuid);
    } else {
        char rt_line[48];
        snprintf(rt_line, sizeof(rt_line), "读取返回 %d", (int)lrt);
        oncall_ui_boot(sg_fb, "未授权", "只有本地功能", rt_line);
    }
    flush_frame(disp);
    tal_system_sleep(5000);

    TDL_DISP_DEV_INFO_T info = {0};
    tdl_disp_dev_get_info(disp, &info);
    PR_NOTICE("display ready: %ux%u fmt=%d", info.width, info.height, info.fmt);

    /* 三个键：短按 + 单击。单击用于 ENTER 的「松手」判定 */
    TDL_BUTTON_CFG_T btn_cfg     = {.long_start_valid_time     = 3000,
                                    .long_keep_timer           = 1000,
                                    .button_debounce_time      = 50,
                                    .button_repeat_valid_count = 2,
                                    .button_repeat_valid_time  = 0};
    const char      *btn_names[] = {"button1", "button2", "button3"};

    for (unsigned i = 0; i < sizeof(btn_names) / sizeof(btn_names[0]); i++) {
        TDL_BUTTON_HANDLE hdl = NULL;
        if (tdl_button_create((char *)btn_names[i], &btn_cfg, &hdl) != OPRT_OK) {
            PR_ERR("button [%s] create failed", btn_names[i]);
            continue;
        }
        tdl_button_event_register(hdl, TDL_BUTTON_PRESS_DOWN, button_cb);
        tdl_button_event_register(hdl, TDL_BUTTON_PRESS_SINGLE_CLICK, button_cb);
        PR_NOTICE("button [%s] ready", btn_names[i]);
    }

    /* 主循环：状态变了才重画，屏本身不闪 */
    while (1) {
        /* 松手后延时翻答案 */
        if (sg_listening && sg_answer_at != 0 && (int32_t)(now_ms() - sg_answer_at) >= 0) {
            sg_answer_at = 0;
            sg_listening = 0;
            sg_page      = PAGE_ANSWER;
            sg_back_at   = now_ms() + 8000; /* 答案看够了自己回常驻页 */
            sg_dirty     = 1;
        }

        /* 答案页停留超时：回常驻页，不用手动按键 */
        if (sg_page == PAGE_ANSWER && sg_back_at != 0 &&
            (int32_t)(now_ms() - sg_back_at) >= 0) {
            sg_back_at = 0;
            sg_page    = PAGE_HOME;
            sg_dirty   = 1;
        }
        if (sg_dirty) {
            sg_dirty = 0;
            draw_current_page();
            rt = flush_frame(disp);
            if (rt != OPRT_OK) {
                PR_ERR("flush failed, rt=%d", rt);
            }
        }

        tal_system_sleep(50);
    }
}

/**
 * @brief main
 *
 * @param argc
 * @param argv
 * @return void
 */
#if OPERATING_SYSTEM == SYSTEM_LINUX
void main(int argc, char *argv[])
{
    user_main();
}
#else

/* Tuya thread handle */
static THREAD_HANDLE ty_app_thread = NULL;

/**
 * @brief  task thread
 *
 * @param[in] arg:Parameters when creating a task
 * @return none
 */
static void tuya_app_thread(void *arg)
{
    user_main();

    tal_thread_delete(ty_app_thread);
    ty_app_thread = NULL;
}

void tuya_app_main(void)
{
    THREAD_CFG_T thrd_param = {0};
    thrd_param.stackDepth   = 1024 * 10;
    thrd_param.priority     = THREAD_PRIO_1;
    thrd_param.thrdname     = "tuya_app_main";

    tal_thread_create_and_start(&ty_app_thread, NULL, NULL, tuya_app_thread, NULL, &thrd_param);
}
#endif
