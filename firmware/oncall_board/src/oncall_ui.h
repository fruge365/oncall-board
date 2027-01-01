/*
 * oncall_ui.h — 「值班牌」三个画面
 *
 * 严格对应参赛方案第 3 章的界面定义：
 *   3.1 常驻层：左上特大字时间、右上日期与星期、一行今日节点
 *   3.2 四个灯位：名称 + 符号 + 一个数字；符号四种（实心圆/空心圆/叉/问号）
 *   3.3 告警页：整屏反白，三行字，停住不消失
 *   3.4 问答页：问题 + 最多四行答案
 *
 * 设备不发声，所有反馈都在屏上。
 */

#ifndef ONCALL_UI_H
#define ONCALL_UI_H

#include <stdint.h>

/* 灯位符号，对应方案表 1 */
typedef enum {
    ONCALL_SYM_OK = 0,    /* 实心圆：指标在阈值内 */
    ONCALL_SYM_WARN = 1,  /* 空心圆：降级 */
    ONCALL_SYM_DOWN = 2,  /* 叉：失联 */
    ONCALL_SYM_UNKNOWN = 3, /* 问号：采集端超时未上报 */
} oncall_sym_t;

typedef struct {
    oncall_sym_t sym;
    const char  *name;  /* 代码仓库 / 内网镜像 / 云主机 / 备份任务 */
    const char  *value; /* 一个数字或一句短语 */
} oncall_lamp_t;

/* 常驻页的全部输入。改成结构体是因为字段变多了：真实时间、电量、
 * 联网状态、采集时刻都要上屏，再堆参数没人读得懂。 */
typedef struct {
    const char          *clock;      /* 09:41，48px 真字模 */
    const char          *date;       /* 周五 01-01 */
    int                  batt_pct;   /* 0..100，-1 表示没读到 */
    int                  charging;   /* 1 表示在充电 */
    int                  net_up;     /* 1 表示云已连 */
    const char          *node;       /* 今日 14:00 发布窗口 */
    const char          *updated;    /* 12:30，最近一次采集的时刻 */
    const oncall_lamp_t *lamps;
    int                  lamp_count;
} oncall_home_t;

/* 常驻页 */
void oncall_ui_home(uint8_t *fb, const oncall_home_t *d);

/* 告警页：整屏反白，停住等人来看 */
void oncall_ui_alert(uint8_t *fb, const char *title, const char *detail, const char *hint);

/* 启动自检页：把授权码读取结果直接画出来。
 * 串口被协处理器占着看不到应用日志，只能靠屏幕确认。 */
void oncall_ui_boot(uint8_t *fb, const char *title, const char *line1, const char *line2);

/* 问答页：问题在上；value 非空时作为大号主数字，lines 为补充说明（最多三行）。
 * progress 为 0..100 时在底部画一根占用条，-1 表示不画。 */
void oncall_ui_answer(uint8_t *fb, const char *question, const char *value, int progress,
                      const char *const *lines, int line_count);

/* 听中页：按下说话时的即时反馈，避免按了没反应 */
void oncall_ui_listen(uint8_t *fb);

/* 语音页：顶部一行是「听你说出来的字」，下面大段是回答。
 * heard 为空时顶部留白；reply 为空时中间显示「正在想…」。 */
void oncall_ui_voice(uint8_t *fb, const char *heard, const char *reply);

/* 状态明细页：和首页灯位区同一套版式（符号 + 名称 + 右对齐值），
 * 只是多了顶部一行标题，看起来是同一个产品而不是两个页面 */
void oncall_ui_status(uint8_t *fb, const char *title, const oncall_lamp_t *lamps, int count);

#endif /* ONCALL_UI_H */
