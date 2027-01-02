/*
 * tuya_app_main.c — 值班牌（OnCall Board）设备端入口
 *
 * 两条运行路径：
 *   A. 板子有涂鸦授权码 -> 连云 + 起 ai_chat（按住确认键说话，云端 ASR 出字、
 *      LLM 流式回答上屏、TTS 自动朗读）。这是参赛要求的「真正调用平台服务」。
 *   B. 没有授权码 -> 保留本地演示（按住确认键翻答案页），至少界面能看。
 *
 * 线程划分（关键）：
 *   - tuya_app_thread：初始化 + 云主循环 tuya_iot_yield（这个调用会阻塞，
 *     空闲时 sleep 500ms、联网后阻塞在网络 poll，所以不能在这里画屏）
 *   - ui 线程：50ms 轮询脏标志，脏了才重画并 flush。墨水屏刷一帧要一两秒，
 *     单独放一个线程刷不会拖住云端心跳。
 *
 * AI 事件回调跑在 AI 自己的线程里，只改共享状态和脏标志，绝不在这里刷屏。
 */

#include <stdio.h>
#include <string.h>

#include "board_com_api.h"
#include "cJSON.h"
#include "font.h"
#include "oncall_ui.h"
#include "tal_api.h"
#include "tal_cli.h"
#include "tdl_button_manage.h"
#include "tdl_display_manage.h"
#include "tdl_power_manage.h"
#include "tkl_network.h"
#include "tkl_output.h"
#include "tkl_wifi.h"
#include "tuya_authorize.h"
#include "tuya_iot.h"
#include "ui_frame.h"

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
#include "netconn_wifi.h"
#endif
#if defined(ENABLE_LIBLWIP) && (ENABLE_LIBLWIP == 1)
#include "lwip_init.h"
#endif
#include "netmgr.h"

#if defined(ENABLE_AI_COMPONENTS) && (ENABLE_AI_COMPONENTS == 1)
#include "ai_chat_main.h"
#endif

/* 名字来自 Kconfig：显示设备 DISPLAY_NAME 默认 "display" */
static char sg_disp_name[] = "display";

/* 一帧 15000 字节，常驻静态区，避免反复分配 */
static uint8_t sg_fb[UI_FRAME_BYTES];

/* 云端产品 ID：先沿用官方 AI 桌面对话 demo 的 PID。
 * 板子出厂如果跑的是别家的待办固件，PID 可能不同，激活不上就要换。 */
#ifndef ONCALL_PRODUCT_ID
#define ONCALL_PRODUCT_ID "zcsqsvltoy071a4j"
#endif

typedef enum {
    PAGE_HOME = 0,
    PAGE_ALERT = 1,
    PAGE_STATUS = 2, /* 状态明细：内容直接来自灯位当前值，不是另一份演示数据 */
} page_t;

/* 语音状态：0 空闲 / 1 在听 / 2 思考 / 3 说话 */
#define VOICE_IDLE 0
#define VOICE_LISTEN 1
#define VOICE_THINK 2
#define VOICE_SPEAK 3

/* 四个灯位对应方案里要盯的四类目标。
 * 「云主机」这一项是真的：每 60 秒去连一次 TCP，连上才算在线。
 * 其余三项还没接数据源，宁可显示 -- 也不编一个数字上去骗人。 */
static char sg_v_repo[8]   = "--";
static char sg_v_mirror[8] = "--";
static char sg_v_host[8]   = "--";
static char sg_v_backup[8] = "--";

static oncall_lamp_t sg_lamps[] = {
    {ONCALL_SYM_UNKNOWN, "代码仓库", sg_v_repo},
    {ONCALL_SYM_UNKNOWN, "内网镜像", sg_v_mirror},
    {ONCALL_SYM_UNKNOWN, "云主机", sg_v_host},
    {ONCALL_SYM_UNKNOWN, "备份任务", sg_v_backup},
};

/* 云主机探测目标：腾讯云控制台那台，8081 是常驻服务端口 */
#define ONCALL_HOST_IP   "43.142.252.233"
#define ONCALL_HOST_PORT 8081

static int count_abnormal(void)
{
    int c = 0;
    for (int i = 0; i < 4; i++) {
        if (sg_lamps[i].sym == ONCALL_SYM_DOWN) {
            c++;
        }
    }
    return c;
}

static int count_unknown(void)
{
    int c = 0;
    for (int i = 0; i < 4; i++) {
        if (sg_lamps[i].sym == ONCALL_SYM_UNKNOWN) {
            c++;
        }
    }
    return c;
}

static TDL_DISP_HANDLE_T sg_disp = NULL;

/* ---- 跨线程共享状态（volatile，单一写入者） ---- */
static volatile int      sg_dirty     = 1;
static volatile int      sg_page      = PAGE_HOME;
static volatile int      sg_voice     = VOICE_IDLE;
static volatile uint32_t sg_last_flush = 0;
static volatile int      sg_listening = 0;   /* 本地降级模式的「在听」 */
static volatile int      sg_net_up    = 0;   /* MQTT 是否已连上 */
static volatile int      sg_ai_ready  = 0;   /* ai_chat 是否初始化成功 */
static volatile uint32_t sg_answer_at = 0;
static volatile uint32_t sg_back_at   = 0;
static volatile uint32_t sg_home_at   = 0;   /* 语音答完后自动回首页的时刻 */

/* 语音缓冲：云端回调里立刻拷贝，cJSON 的字符串随时会被释放，不能存指针 */
static char sg_heard[96];   /* 识别到的用户原话 */
static char sg_reply[320];  /* 累积的机器回答 */

static tuya_iot_client_t  sg_client;
static tuya_iot_license_t sg_license;

/* 电池：板级已注册 power 设备（ADC_BAT 走 P25，分压 4.005，IP2332 充电脚），
 * 这里只负责定时读出来画到屏上。读完不立刻刷，等 ui 线程下一轮统一刷。 */
static TDL_POWER_HANDLE sg_pwr      = NULL;
static volatile int     sg_batt_pct = -1;  /* -1 表示还没读成功 */
static volatile int     sg_charging = 0;

/* 最近一次采集数据的时刻，画在首页右下角，让「这屏数据有多新」看得见 */
static char sg_updated[8] = "--:--";

static uint32_t now_ms(void)
{
    return (uint32_t)tal_system_get_millisecond();
}

/* 读一次电量与充电状态。失败就保持上一次的值，不把 -1 画到屏上。 */
static void update_battery(void)
{
    if (sg_pwr == NULL) {
        return;
    }

    uint8_t pct = 0;
    if (tdl_power_battery_get_percent(sg_pwr, &pct) == OPRT_OK) {
        sg_batt_pct = pct;
    }

    TDL_CHG_STATE_E st = TDL_CHG_DISCHARGE;
    if (tdl_power_charger_get_state(sg_pwr, &st) == OPRT_OK) {
        sg_charging = (st != TDL_CHG_DISCHARGE);
    }

    /* 打一条日志：电量这块屏上只有图标和数字，出问题没法从界面反推，
     * 必须有原始读数可对 */
    PR_NOTICE("batt pct=%d chg=%d", (int)sg_batt_pct, (int)sg_charging);
}

/* ---------------- 云主机探测 ---------------- */

/* 真去连一次 TCP：连得上才算在线。非阻塞 connect + select 1.5 秒超时，
 * 比阻塞 connect 那种二十秒默认超时安全，不会把 UI 线程拖住。
 * 没联网时不报「失联」——那是设备自己的问题，不是云主机的问题。 */
static void probe_host(void)
{
    if (!sg_net_up) {
        snprintf(sg_v_host, sizeof(sg_v_host), "--");
        sg_lamps[2].sym = ONCALL_SYM_UNKNOWN;
        return;
    }

    int ok = 0;
    int fd = tkl_net_socket_create(PROTOCOL_TCP);

    if (fd >= 0) {
        tkl_net_set_block(fd, FALSE);

        TUYA_ERRNO r = tkl_net_connect(fd, tkl_net_str2addr(ONCALL_HOST_IP), ONCALL_HOST_PORT);
        if (r == 0) {
            ok = 1;
        } else {
            TUYA_FD_SET_T ws;
            tkl_net_fd_zero(&ws);
            tkl_net_fd_set(fd, &ws);
            if (tkl_net_select(fd + 1, NULL, &ws, NULL, 1500) > 0 &&
                tkl_net_fd_isset(fd, &ws)) {
                ok = 1;
            }
        }
        tkl_net_close(fd);
    }

    snprintf(sg_v_host, sizeof(sg_v_host), "%s", ok ? "在线" : "失联");
    sg_lamps[2].sym = ok ? ONCALL_SYM_OK : ONCALL_SYM_DOWN;

    PR_NOTICE("probe %s:%d -> %s", ONCALL_HOST_IP, ONCALL_HOST_PORT, ok ? "up" : "down");
    sg_dirty = 1;
}

/* 真实时间与日期。注意 tal_time_get() 走的是 gmtime，拿到的是 UTC，
 * 直接上屏会比北京时间慢整整 8 小时——之前就是这个坑。这里按
 * 「云端下发的时区」换算成本地时间，云端还没下发时（s_time_tz 为 0）
 * 按东八区兜底，宁可相信设备在中国，也不要显示慢 8 小时的钟。 */
static void build_time_strings(char *clock, int cn, char *date, int dn)
{
    TIME_T    t  = tal_time_get_posix();
    POSIX_TM_S tm = {0};
    int        tz = 0;

    /* RTC 掉电后开机拿到的是个假时间（今天实测是 08:00:08，时间戳看着很新），
     * 光靠时间戳大小判不出来，必须问「云端校过时没有」。
     * 没校时就写「未校时」，别把 08:00 当真钟摆给人看 */
    if (tal_time_check_time_sync() != OPRT_OK || t < (TIME_T)1700000000) {
        snprintf(clock, cn, "--:--");
        snprintf(date, dn, "未校时");
        return;
    }

    if (tal_time_get_time_zone_seconds(&tz) != OPRT_OK || tz == 0) {
        TIME_T lt = t + (TIME_T)(8 * 3600);
        if (tal_time_gmtime_r(&lt, &tm) == NULL) {
            snprintf(clock, cn, "--:--");
            snprintf(date, dn, "未校时");
            return;
        }
    } else if (tal_time_get_local_time_custom(t, &tm) != OPRT_OK) {
        snprintf(clock, cn, "--:--");
        snprintf(date, dn, "未校时");
        return;
    }

    snprintf(clock, cn, "%02d:%02d", tm.tm_hour, tm.tm_min);

    static const char *const wd[] = {"周日", "周一", "周二", "周三", "周四", "周五", "周六"};
    int                     w     = (tm.tm_wday >= 0 && tm.tm_wday < 7) ? tm.tm_wday : 0;
    snprintf(date, dn, "%s %02d-%02d", wd[w], tm.tm_mon + 1, tm.tm_mday);
}

/* ---------------- 语音状态锁存 ---------------- */

/* 一轮对话只许往前走：听 → 想 → 说。
 * TTS 的 PLAY/TEXT 事件和 ASR 事件是两路异步流，交错起来会产生
 * 「说 → 想」这种假回退；原来直接给 sg_voice 赋值，屏上就在两套版式
 * 之间来回切。现在回退一律吞掉，页面只有一条推进路径。 */
static void voice_enter(int st)
{
    sg_voice = st;
    sg_dirty = 1;
}

static void voice_advance(int st)
{
    if (st > sg_voice) {
        sg_voice = st;
        sg_dirty = 1;
    }
}

static void voice_stop(void)
{
    sg_voice = VOICE_IDLE;
    sg_dirty = 1;
}

/* ---------------- 语音事件 ---------------- */

#if defined(ENABLE_AI_COMPONENTS) && (ENABLE_AI_COMPONENTS == 1)
static int append_reply(const AI_NOTIFY_TEXT_T *t)
{
    if (t == NULL || t->data == NULL || t->datalen == 0) {
        return 0;
    }

    int cur = (int)strlen(sg_reply);
    int n   = (int)t->datalen;

    if (cur + n >= (int)sizeof(sg_reply)) {
        n = (int)sizeof(sg_reply) - 1 - cur;
    }
    if (n <= 0) {
        return 0;
    }

    memcpy(sg_reply + cur, t->data, n);
    sg_reply[cur + n] = '\0';
    return n;
}

static void ai_evt_cb(AI_NOTIFY_EVENT_T *evt)
{
    if (evt == NULL) {
        return;
    }

    AI_NOTIFY_TEXT_T *t = (AI_NOTIFY_TEXT_T *)evt->data;

    switch (evt->type) {
    case AI_USER_EVT_MODE_STATE_UPDATE: {
        int st = (int)(uintptr_t)evt->data;

        if (st == AI_MODE_STATE_LISTEN) {
            /* 同一个状态会被反复上报（心跳）：重复上报就不要再清一次文字，
             * 否则已经长出来的回答被清空，屏上看着就是「闪一下变空」 */
            if (sg_voice != VOICE_LISTEN) {
                sg_heard[0] = '\0';
                sg_reply[0] = '\0';
                /* 新的一轮开始，上一轮那个「6 秒后清屏」的定时器必须撤销，
                 * 否则它到点会把这一轮刚识别出来的字清掉 */
                sg_home_at = 0;
                voice_enter(VOICE_LISTEN);
            }
        } else if (st == AI_MODE_STATE_THINK) {
            voice_advance(VOICE_THINK);
        } else if (st == AI_MODE_STATE_SPEAK) {
            voice_advance(VOICE_SPEAK);
        }
        /* IDLE 不在这里直接收：收到 IDLE 时 TTS 可能还有尾巴，
         * 由 PLAY_END / ASR 出错收尾，避免「说 → idle → 说」来回跳 */
    } break;

    /* 识别成功：event->data 直接就是用户说的那句话 */
    case AI_USER_EVT_ASR_OK: {
        sg_heard[0] = '\0';
        if (t != NULL && t->data != NULL && t->datalen > 0) {
            int n = (t->datalen < sizeof(sg_heard) - 1) ? (int)t->datalen : (int)sizeof(sg_heard) - 1;
            memcpy(sg_heard, t->data, n);
            sg_heard[n] = '\0';
        }
        voice_advance(VOICE_THINK);
    } break;

    case AI_USER_EVT_ASR_EMPTY:
    case AI_USER_EVT_ASR_ERROR: {
        sg_heard[0] = '\0';
        snprintf(sg_reply, sizeof(sg_reply), "没听清，请再说一遍");
        voice_stop();
        sg_home_at = now_ms() + 5000;
    } break;

    /* LLM 回答是流式回来的：START 清空、DATA 追加、STOP 收尾 */
    case AI_USER_EVT_TEXT_STREAM_START:
    case AI_USER_EVT_TEXT_STREAM_DATA:
    case AI_USER_EVT_TEXT_STREAM_STOP: {
        if (evt->type == AI_USER_EVT_TEXT_STREAM_START) {
            sg_reply[0] = '\0';
            voice_advance(VOICE_SPEAK);
        }
        /* 只有真的追加到字才重绘：空分片也置 dirty 的话，屏会白刷一整屏 */
        if (append_reply(t) > 0) {
            sg_dirty = 1;
        }
    } break;

    /* 一句话播完：留几秒让人看完文字，再自己回首页 */
    case AI_USER_EVT_PLAY_END: {
        voice_stop();
        sg_home_at = now_ms() + 6000;
    } break;

    default:
        break;
    }
}
#endif

/* ---------------- 云端事件 ---------------- */

static void iot_evt_cb(tuya_iot_client_t *client, tuya_event_msg_t *event)
{
    (void)client;

    if (event == NULL) {
        return;
    }

    switch (event->id) {
    case TUYA_EVENT_BIND_START:
        /* 进配网了：屏上得告诉人「现在要拿手机来配」，否则一片安静 */
        sg_net_up = 0;
        sg_dirty  = 1;
        break;

    case TUYA_EVENT_MQTT_CONNECTED:
        sg_net_up = 1;
        sg_dirty  = 1;
        break;

    case TUYA_EVENT_MQTT_DISCONNECT:
        sg_net_up = 0;
        sg_dirty  = 1;
        break;

    default:
        break;
    }
}

static bool iot_net_check(void)
{
    netmgr_status_e status = NETMGR_LINK_DOWN;
    netmgr_conn_get(NETCONN_AUTO, NETCONN_CMD_STATUS, &status);
    return status != NETMGR_LINK_DOWN;
}

/* ---------------- 绘制 ---------------- */

static OPERATE_RET flush_frame(TDL_DISP_HANDLE_T disp)
{
    uint32_t              t0  = now_ms();
    OPERATE_RET           ret;
    TDL_DISP_FRAME_BUFF_T buf = {0};
    buf.type                  = DISP_FB_TP_SRAM;
    buf.fmt                   = TUYA_PIXEL_FMT_MONOCHROME;
    buf.x_start               = 0;
    buf.y_start               = 0;
    buf.width                 = UI_W;
    buf.height                = UI_H;
    buf.len                   = UI_FRAME_BYTES;
    buf.frame                 = sg_fb;

    ret = tdl_disp_dev_flush(disp, &buf);

    /* 屏刷一次的实际耗时（含驱动等待 busy）：这是整机「多久能看出变化」的上限 */
    PR_NOTICE("flush cost %ums ret=%d", (unsigned)(now_ms() - t0), ret);
    return ret;
}

static void draw_current_page(void)
{
    /* 对话期间屏上永远是同一个页面：在听 / 在想 / 在说共用一副骨架，
     * 只有文字在变，版式不动 —— 看起来是一个页面在推进，不是几页来回跳 */
    if (sg_voice == VOICE_LISTEN) {
        oncall_ui_voice(sg_fb, ONCALL_STAGE_LISTEN, sg_heard, NULL);
        return;
    }
    if (sg_voice == VOICE_THINK) {
        oncall_ui_voice(sg_fb, ONCALL_STAGE_THINK, sg_heard, NULL);
        return;
    }

    /* 在说，或说完了还留着答案看几秒：都是同一个对话页 */
    if (sg_voice == VOICE_SPEAK || (sg_reply[0] != '\0' && sg_home_at != 0)) {
        oncall_ui_voice(sg_fb, ONCALL_STAGE_SPEAK, sg_heard, sg_reply);
        return;
    }

    if (sg_listening) {
        oncall_ui_voice(sg_fb, ONCALL_STAGE_LISTEN, sg_heard, NULL);
        return;
    }

    switch (sg_page) {
    case PAGE_ALERT: {
        const char *bad = NULL;
        for (int i = 0; i < 4; i++) {
            if (sg_lamps[i].sym == ONCALL_SYM_DOWN) {
                bad = sg_lamps[i].name;
                break;
            }
        }

        if (bad != NULL) {
            char title[40];
            snprintf(title, sizeof(title), "%s 失联", bad);
            oncall_ui_alert(sg_fb, title, "刚刚探测失败，正在重试", "按上下键返回");
        } else {
            oncall_ui_alert(sg_fb, "暂无异常", "四项指标都在阈值内", "按上下键返回");
        }
    } break;

    case PAGE_STATUS: {
        char q[40];
        int  bad = count_abnormal();
        int  unk = count_unknown();

        if (bad > 0) {
            snprintf(q, sizeof(q), "系统状态 · %d 项异常", bad);
        } else if (unk > 0) {
            snprintf(q, sizeof(q), "系统状态 · %d 项未采集", unk);
        } else {
            snprintf(q, sizeof(q), "系统状态 · 全部正常");
        }

        oncall_ui_status(sg_fb, q, sg_lamps, 4);
    } break;

    case PAGE_HOME:
    default: {
        /* 没联网时第二行直接给配网指引：否则用户按了说话没反应，不知道为什么 */
        const char   *node = sg_net_up ? "今日 14:00 发布窗口" : "待配网：用涂鸦应用加设备";
        char          clock[8];
        char          date[16];
        oncall_home_t hd;

        build_time_strings(clock, sizeof(clock), date, sizeof(date));

        hd.clock      = clock;
        hd.date       = date;
        hd.batt_pct   = sg_batt_pct;
        hd.charging   = sg_charging;
        hd.net_up     = sg_net_up;
        hd.node       = node;
        hd.updated    = sg_updated;
        hd.lamps      = sg_lamps;
        hd.lamp_count = (int)(sizeof(sg_lamps) / sizeof(sg_lamps[0]));

        oncall_ui_home(sg_fb, &hd);
    } break;
    }
}

/* ---------------- 按键 ---------------- */

static void button_cb(char *name, TDL_BUTTON_TOUCH_EVENT_E event, void *argc)
{
    (void)argc;

    if (name == NULL) {
        return;
    }

    /* 语音进行中不响应翻页，避免把正在显示的识别结果顶掉 */
    if (sg_voice != VOICE_IDLE) {
        return;
    }

    /* 确认键的两种归属：
     * - AI 已就绪：这个键由 ai_chat 内部创建的「ai_chat_button」独占，
     *   我们这边一律不碰。否则本地降级那套会在长按说话的同一瞬间
     *   把屏翻到状态页，正在显示的识别结果就被顶掉了。
     * - 没有 AI（未授权/降级）：自己当「按住说话」用，松手 1.5 秒后翻状态页。 */
    if (strcmp(name, "ai_chat_button") == 0) {
        if (sg_ai_ready) {
            return;
        }
        if (event == TDL_BUTTON_PRESS_DOWN) {
            sg_listening = 1;
            sg_answer_at = 0;
            sg_dirty     = 1;
        } else if (event == TDL_BUTTON_PRESS_SINGLE_CLICK && sg_listening) {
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
        sg_home_at   = 0;
        sg_reply[0]  = '\0';
        sg_heard[0]  = '\0';
        if (sg_page != PAGE_HOME) {
            sg_page = PAGE_HOME;
        } else if (strcmp(name, "button2") == 0 && count_abnormal() > 0) {
            sg_page = PAGE_ALERT;
        } else {
            sg_page    = PAGE_STATUS;
            sg_back_at = now_ms() + 20000; /* 明细页看够了自己回去，别把人困住 */
        }
        sg_dirty = 1;
    }
}

/* ---------------- UI 线程 ---------------- */

static void ui_task(void *arg)
{
    (void)arg;

    /* 电量每 30 秒刷一次：墨水屏整屏刷一次一两秒，没必要更密 */
    uint32_t batt_next = 0;

    /* 时间每 5 秒对一次，只有分钟真的变了才重绘：
     * 否则每 5 秒白闪一次，比不走字的钟还难看 */
    uint32_t clock_next     = 0;
    char     last_clock[8]  = "";

    /* 云主机每 60 秒探一次，上来先探一回，别等一分钟才出结果 */
    uint32_t host_next = 0;

    for (;;) {
        if ((int32_t)(now_ms() - batt_next) >= 0) {
            batt_next = now_ms() + 30000;
            update_battery();
            sg_dirty = 1;
        }

        if ((int32_t)(now_ms() - host_next) >= 0) {
            host_next = now_ms() + 60000;
            probe_host();
        }

        if ((int32_t)(now_ms() - clock_next) >= 0) {
            clock_next = now_ms() + 5000;

            char clock[8];
            char date[16];
            build_time_strings(clock, sizeof(clock), date, sizeof(date));

            if (strcmp(clock, last_clock) != 0) {
                snprintf(last_clock, sizeof(last_clock), "%s", clock);
                snprintf(sg_updated, sizeof(sg_updated), "%s", clock);
                sg_dirty = 1;
            }
        }

        /* 本地降级模式：松手 1.5 秒后翻答案页 */
        if (sg_listening && sg_answer_at != 0 && (int32_t)(now_ms() - sg_answer_at) >= 0) {
            sg_answer_at = 0;
            sg_listening = 0;
            sg_page      = PAGE_STATUS;
            sg_back_at   = now_ms() + 8000;
            sg_dirty     = 1;
        }

        /* 答案页停留超时回常驻页 */
        if (sg_page != PAGE_HOME && sg_back_at != 0 && (int32_t)(now_ms() - sg_back_at) >= 0) {
            sg_back_at = 0;
            sg_page    = PAGE_HOME;
            sg_dirty   = 1;
        }

        /* 语音答完停留超时：清掉文字回首页，不用按任何键 */
        if (sg_home_at != 0 && (int32_t)(now_ms() - sg_home_at) >= 0) {
            sg_home_at  = 0;
            sg_reply[0] = '\0';
            sg_heard[0] = '\0';
            sg_dirty    = 1;
        }

        /* 墨水屏整屏刷一次实测 570-820ms。比这更快地重复刷新，屏还没刷完
         * 就又来一帧，残影叠上去就是花屏。这里卡住最小间隔 900ms：
         * 这期间所有变化只攒在状态里，到点一次画完、一次刷完。 */
        if (sg_dirty && (sg_last_flush == 0 || (int32_t)(now_ms() - sg_last_flush) >= 900)) {
            sg_dirty = 0;
            draw_current_page();
            if (sg_disp != NULL) {
                flush_frame(sg_disp);
            }
            sg_last_flush = now_ms();
        }

        tal_system_sleep(50);
    }
}

/* ---------------- 本地降级模式 ---------------- */

/* 没读到授权码时，自己把确认键开成普通按键，至少演示页还能翻。
 * 授权成功时这个键由 ai_chat 内部接管，这里绝不能重复创建。 */
static void open_local_buttons(void)
{
    TDL_BUTTON_CFG_T btn_cfg     = {.long_start_valid_time     = 3000,
                                    .long_keep_timer           = 1000,
                                    .button_debounce_time      = 50,
                                    .button_repeat_valid_count = 2,
                                    .button_repeat_valid_time  = 0};
    const char      *btn_names[] = {"ai_chat_button", "button2", "button3"};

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
}

/* 授权成功时只接管上下键；确认键留给 ai_chat */
static void open_page_buttons(void)
{
    TDL_BUTTON_CFG_T btn_cfg     = {.long_start_valid_time     = 3000,
                                    .long_keep_timer           = 1000,
                                    .button_debounce_time      = 50,
                                    .button_repeat_valid_count = 2,
                                    .button_repeat_valid_time  = 0};
    const char      *btn_names[] = {"button2", "button3"};

    for (unsigned i = 0; i < sizeof(btn_names) / sizeof(btn_names[0]); i++) {
        TDL_BUTTON_HANDLE hdl = NULL;
        if (tdl_button_create((char *)btn_names[i], &btn_cfg, &hdl) != OPRT_OK) {
            PR_ERR("button [%s] create failed", btn_names[i]);
            continue;
        }
        tdl_button_event_register(hdl, TDL_BUTTON_PRESS_DOWN, button_cb);
        PR_NOTICE("button [%s] ready", btn_names[i]);
    }
}

/**
 * @brief 应用主逻辑
 *
 * 初始化顺序严格照官方 tuya_t5_pocket_ai：kv 必须最先（authorize 读的是
 * kv 里的分区），跳过 kv 直接 authorize_init 会让设备进无限重启。
 */
static void user_main(void)
{
    cJSON_InitHooks(&(cJSON_Hooks){.malloc_fn = tal_malloc, .free_fn = tal_free});

    tal_log_init(TAL_LOG_LEVEL_DEBUG, 1024, (TAL_LOG_OUTPUT_CB)tkl_log_output);

    tal_kv_init(&(tal_kv_cfg_t){
        .seed = "vmlkasdh93dlvlcy",
        .key  = "dflfuap134ddlduq",
    });
    tal_sw_timer_init();
    tal_workq_init();
    tal_time_service_init();
    tal_cli_init();

    board_register_hardware();

    /* 板级注册完才有 power 设备，这里拿到句柄才能在屏上画电量 */
    sg_pwr = tdl_power_find(POWER_NAME);
    if (sg_pwr == NULL) {
        PR_WARN("power device not found, battery will not show");
    }

    /* 读板子出厂烧的授权码：读到 UUID 才能连涂鸦云，语音问答才有得做 */
    tuya_authorize_init();
    OPERATE_RET lrt = tuya_authorize_read(&sg_license);
    int         authorized = (lrt == OPRT_OK && sg_license.uuid != NULL);

    /* 屏：串口被协处理器占着看不到应用日志，屏幕是唯一能确认状态的通道 */
    sg_disp = tdl_disp_find_dev(sg_disp_name);
    if (sg_disp == NULL) {
        PR_ERR("display device [%s] not registered", sg_disp_name);
        return;
    }
    if (tdl_disp_dev_open(sg_disp) != OPRT_OK) {
        PR_ERR("open display failed");
        sg_disp = NULL;
        return;
    }

    if (authorized) {
        oncall_ui_boot(sg_fb, "已授权", "正在连涂鸦云", sg_license.uuid);
    } else {
        char rt_line[48];
        snprintf(rt_line, sizeof(rt_line), "读取返回 %d", (int)lrt);
        oncall_ui_boot(sg_fb, "未授权", "只有本地演示", rt_line);
    }
    flush_frame(sg_disp);
    tal_system_sleep(3000);

    /* UI 线程先起来：之后所有绘制都在它里面做 */
    static THREAD_HANDLE ui_hdl = NULL;
    THREAD_CFG_T         thrd   = {0};
    thrd.stackDepth             = 1024 * 6;
    thrd.priority               = THREAD_PRIO_2;
    thrd.thrdname               = "oncall_ui";
    if (tal_thread_create_and_start(&ui_hdl, NULL, NULL, ui_task, NULL, &thrd) != OPRT_OK) {
        PR_ERR("ui thread create failed");
        return;
    }

    if (!authorized) {
        /* 没有授权码：纯本地，按键本地演示 */
        open_local_buttons();
        for (;;) {
            tal_system_sleep(1000);
        }
    }

    /* ---- 走到这里说明有授权码，开始连云 ---- */
    int ret = tuya_iot_init(&sg_client, &(const tuya_iot_config_t){
                                               .software_ver  = "1.0.0",
                                               .productkey    = ONCALL_PRODUCT_ID,
                                               .uuid          = sg_license.uuid,
                                               .authkey       = sg_license.authkey,
                                               .event_handler = iot_evt_cb,
                                               .network_check = iot_net_check,
                                           });
    if (ret != OPRT_OK) {
        PR_ERR("tuya_iot_init failed, rt=%d", ret);
        oncall_ui_boot(sg_fb, "云初始化失败", "退回本地模式", NULL);
        flush_frame(sg_disp);
        open_local_buttons();
        for (;;) {
            tal_system_sleep(1000);
        }
    }

#if defined(ENABLE_LIBLWIP) && (ENABLE_LIBLWIP == 1)
    TUYA_LwIP_Init();
#endif

    netmgr_type_e type = 0;
#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    type |= NETCONN_WIFI;
#endif
    netmgr_init(type);

#if defined(ENABLE_WIFI) && (ENABLE_WIFI == 1)
    /* 蓝牙 + 热点双通道配网：手机上用涂鸦 App 加设备即可，不用在代码里写死 WiFi */
    netmgr_conn_set(NETCONN_WIFI, NETCONN_CMD_NETCFG, &(netcfg_args_t){.type = NETCFG_TUYA_BLE | NETCFG_TUYA_WIFI_AP});
#endif

#if defined(ENABLE_AI_COMPONENTS) && (ENABLE_AI_COMPONENTS == 1)
    /* 按住说话模式：长按 400ms 开始录音，松手上行，云端识别 + 回答 + 朗读 */
    AI_CHAT_MODE_CFG_T ai_cfg = {
        .default_mode = AI_CHAT_MODE_HOLD,
        .default_vol  = 70,
        .evt_cb       = ai_evt_cb,
    };
    if (ai_chat_init(&ai_cfg) == OPRT_OK) {
        sg_ai_ready = 1;
        PR_NOTICE("ai chat ready");
    } else {
        PR_ERR("ai_chat_init failed");
    }
#endif

    tuya_iot_start(&sg_client);

    tkl_wifi_set_lp_mode(0, 0);

    open_page_buttons();

    /* 云主循环：yield 会阻塞（空闲 sleep 500ms、联网后阻塞在网络 poll），
     * 所以屏刷新不能放这里，已经在 ui 线程里跑 */
    for (;;) {
        tuya_iot_yield(&sg_client);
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
