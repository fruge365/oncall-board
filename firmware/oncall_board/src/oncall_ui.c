/*
 * oncall_ui.c — 「值班牌」画面排版
 *
 * 400x300。左侧留 16，右侧收到 384。
 *
 * 设计取向：
 * 1. 只有黑白，所以靠字号差建立层次，不靠线框堆砌。分隔线只留两条
 *    （时间带下方、底栏上方），灯位之间用行距分开。
 * 2. 时间是刻意放大的唯一元素；其余全部退到 24px / 12px 两档。
 * 3. 右侧数字统一 24px 并与名称同基线，避免小字被忽略。
 */

#include "oncall_ui.h"

#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "font.h"
#include "ui_frame.h"

#define MARGIN_X 16
#define RIGHT_X (UI_W - MARGIN_X)

/* 画一个灯位符号，cy 为垂直中心 */
static void draw_symbol(uint8_t *fb, oncall_sym_t sym, int cx, int cy, int black)
{
    const int r = 8;

    switch (sym) {
    case ONCALL_SYM_OK:
        ui_circle(fb, cx, cy, r, black, 1);
        break;

    case ONCALL_SYM_WARN:
        /* 两圈叠出「有环但线粗」的观感，远看才认得出是空心 */
        ui_circle(fb, cx, cy, r, black, 0);
        ui_circle(fb, cx, cy, r - 1, black, 0);
        break;

    case ONCALL_SYM_DOWN:
        /* 两条 45 度粗线交叉 */
        for (int i = -r; i <= r; i++) {
            ui_pixel(fb, cx + i, cy + i, black);
            ui_pixel(fb, cx + i, cy + i + 1, black);
            ui_pixel(fb, cx + i, cy - i, black);
            ui_pixel(fb, cx + i, cy - i + 1, black);
        }
        break;

    case ONCALL_SYM_UNKNOWN:
    default:
        /* 问号走字体。半角逻辑宽 12，故左移 6 才落在符号轴上；
         * 问号的墨迹重心偏上（圆弧重、底点轻），比中线再压低 1px */
        font_draw(fb, "?", cx - 6, cy - 11, FONT_M, black);
        break;
    }
}

/* 电池图标：外框 + 正极凸起 + 按比例填充，比再写一个「78%」更像设备该有的样子 */
static void draw_battery(uint8_t *fb, int x, int y, int pct, int charging)
{
    const int w = 30;
    const int h = 15;
    int       fill = 0;

    ui_rect(fb, x, y, w, h, 1);
    ui_fill_rect(fb, x + w, y + 4, 2, 5, 1); /* 正极小凸起 */

    if (pct >= 0) {
        if (pct > 100) {
            pct = 100;
        }
        if (pct > 0) {
            fill = (w - 4) * pct / 100;
            /* 8% 时按比例只有 2px，屏上就是一条看不清的细线，看着像图标坏了。
             * 给个最小值，宁可略超也不让人以为没画出来。 */
            if (fill < 4) {
                fill = 4;
            }
        }
        if (fill > 0) {
            ui_fill_rect(fb, x + 2, y + 2, fill, h - 4, 1);
        }
    }

    /* 充电中：电池框内靠右压一条竖线。
     * 竖线必须自己判断能不能看见——填充够宽时它是挖白线（踩在黑块上），
     * 电量很低时填充不到这儿，就画黑线（踩在白底上）。
     * 早先用固定白色斜线，满电时被黑填充吃掉、低电时落在白底上，
     * 两头都看不见，等于没有充电指示。 */
    if (charging) {
        int bx  = x + w - 6;
        int ink = (fill < (w - 8)) ? 1 : 0;
        ui_fill_rect(fb, bx, y + 2, 2, h - 4, ink);
    }
}

void oncall_ui_home(uint8_t *fb, const oncall_home_t *d)
{
    ui_clear(fb, 1);

    if (d == NULL) {
        return;
    }

    /* ---- 上段：时间带 ---- */
    if (d->clock != NULL) {
        font_draw(fb, d->clock, MARGIN_X - 3, 2, FONT_N, 1);
    }

    /* 右上：电池 + 百分比。百分比贴着图标左边排，右边界统一到 RIGHT_X */
    {
        const int icon_w = 30;
        int       icon_x = RIGHT_X - icon_w - 3; /* 给正极凸起留 2px，别被屏右边界裁掉 */
        int       txt_y  = 8;

        draw_battery(fb, icon_x, txt_y + 6, d->batt_pct, d->charging);

        if (d->batt_pct >= 0) {
            char t[8];
            snprintf(t, sizeof(t), "%d%%", d->batt_pct);
            int tw = font_text_width(t, FONT_M);
            font_draw(fb, t, icon_x - 10 - tw, txt_y, FONT_M, 1);
        }
    }

    /* 第二行：左边日期，右边联网状态 */
    if (d->date != NULL) {
        font_draw(fb, d->date, MARGIN_X, 56, FONT_S, 1);
    }
    {
        const char *net = d->net_up ? "云已连" : "未连网";
        int         nw  = font_text_width(net, FONT_S);
        int         nx  = RIGHT_X - nw;

        if (d->net_up) {
            ui_fill_rect(fb, nx - 8, 61, 5, 5, 1);
        } else {
            ui_rect(fb, nx - 8, 61, 5, 5, 1);
        }
        font_draw(fb, net, nx, 56, FONT_S, 1);
    }

    ui_hline(fb, MARGIN_X, 74, RIGHT_X - MARGIN_X, 1);

    /* ---- 中段：四个灯位。行高压到 46，把底注的空间让出来 ---- */
    const int row_h = 44;
    int       cy    = 100;

    for (int i = 0; i < d->lamp_count && i < 4; i++) {
        draw_symbol(fb, d->lamps[i].sym, MARGIN_X + 8, cy, 1);

        font_draw(fb, d->lamps[i].name, MARGIN_X + 34, cy - 12, FONT_M, 1);

        if (d->lamps[i].value != NULL) {
            int vw = font_text_width(d->lamps[i].value, FONT_M);
            font_draw(fb, d->lamps[i].value, RIGHT_X - vw, cy - 12, FONT_M, 1);
        }

        cy += row_h;
    }

    /* ---- 下段：今日节点 + 采集时刻。这是信息，不是操作提示 ---- */
    ui_hline(fb, MARGIN_X, 258, RIGHT_X - MARGIN_X, 1);

    if (d->node != NULL) {
        font_draw(fb, d->node, MARGIN_X, 272, FONT_S, 1);
    }
    if (d->updated != NULL) {
        int uw = font_text_width(d->updated, FONT_S);
        font_draw(fb, d->updated, RIGHT_X - uw, 272, FONT_S, 1);
    }
}

void oncall_ui_alert(uint8_t *fb, const char *title, const char *detail, const char *hint)
{
    /* 3.3 整屏反白：出事才翻，翻过来就停住。
     * 三行全部居中，反白页上居中比左对齐更有「被通知」的感觉。 */
    ui_clear(fb, 0);

    /* 第一行大字：哪一台 */
    if (title != NULL) {
        int tw = font_text_width(title, FONT_L);
        font_draw(fb, title, (UI_W - tw) / 2, 64, FONT_L, 0);
    }

    /* 第二行：问题和起始时间 */
    if (detail != NULL) {
        int dw = font_text_width(detail, FONT_M);
        font_draw(fb, detail, (UI_W - dw) / 2, 148, FONT_M, 0);
    }

    /* 反白页上的线要粗一点才立得住 */
    ui_fill_rect(fb, MARGIN_X, 198, RIGHT_X - MARGIN_X, 2, 0);

    /* 第三行：怎么关掉它 */
    if (hint != NULL) {
        int hw = font_text_width(hint, FONT_M);
        font_draw(fb, hint, (UI_W - hw) / 2, 226, FONT_M, 0);
    }
}

void oncall_ui_boot(uint8_t *fb, const char *title, const char *line1, const char *line2)
{
    ui_clear(fb, 1);

    if (title != NULL) {
        int tw = font_text_width(title, FONT_L);
        font_draw(fb, title, (UI_W - tw) / 2, 88, FONT_L, 1);
    }

    if (line1 != NULL) {
        int w = font_text_width(line1, FONT_M);
        font_draw(fb, line1, (UI_W - w) / 2, 158, FONT_M, 1);
    }

    if (line2 != NULL) {
        int w = font_text_width(line2, FONT_S);
        font_draw(fb, line2, (UI_W - w) / 2, 204, FONT_S, 1);
    }
}

void oncall_ui_answer(uint8_t *fb, const char *question, const char *value, int progress,
                      const char *const *lines, int line_count)
{
    ui_clear(fb, 1);

    /* 问题用小字留在顶部，方便事后确认刚才问的是哪一句 */
    if (question != NULL) {
        font_draw(fb, question, MARGIN_X, 14, FONT_S, 1);
    }
    ui_hline(fb, MARGIN_X, 36, RIGHT_X - MARGIN_X, 1);

    /* 有占用条时内容区收窄，把条留给底部 */
    const int top    = 44;
    const int bottom = (progress >= 0) ? 214 : 288;
    const int n      = (line_count > 4) ? 4 : line_count;

    /* 四行时行距收到 40，四行共 160，加上标题仍落在 274 的底线内 */
    const int line_h = (n >= 4) ? 40 : 44;

    int block = 0;
    if (value != NULL) {
        block += 62;
    }
    block += n * line_h;

    int y = top + ((bottom - top) - block) / 2;
    if (y < top) {
        y = top;
    }

    /* 大数字与下面的文字共用一条左边界。
     * 48px 数字是从 24px 字模放大来的，字框里本身带几像素左留白，
     * 所以往左退 6px，墨迹才跟 24px 文字对得上。 */
    if (value != NULL) {
        font_draw(fb, value, MARGIN_X - 6, y, FONT_N, 1);
        y += 62;
    }

    /* 补充说明：24px，全部从同一条左边界起排。
     * 以空格开头的行视为上一行的续行，缩进一级。 */
    for (int i = 0; i < n; i++) {
        const char *s = lines[i];
        if (s == NULL || s[0] == '\0') {
            continue;
        }

        int         cont = (s[0] == ' ');
        const char *body = s;
        while (*body == ' ') {
            body++;
        }

        font_draw(fb, body, MARGIN_X + (cont ? 24 : 0), y, FONT_M, 1);
        y += line_h;
    }

    /* 占用条：黑框 + 实心填充，墨水屏上比再写一句「剩 12%」直观 */
    if (progress >= 0) {
        const int bar_y = 232;
        const int bar_h = 18;
        const int bar_w = RIGHT_X - MARGIN_X;

        if (progress > 100) {
            progress = 100;
        }
        ui_rect(fb, MARGIN_X, bar_y, bar_w, bar_h, 1);
        ui_rect(fb, MARGIN_X + 1, bar_y + 1, bar_w - 2, bar_h - 2, 1);
        ui_fill_rect(fb, MARGIN_X + 2, bar_y + 2, (bar_w - 4) * progress / 100, bar_h - 4, 1);
    }
}

void oncall_ui_status(uint8_t *fb, const char *title, const oncall_lamp_t *lamps, int count)
{
    ui_clear(fb, 1);

    if (title != NULL) {
        font_draw(fb, title, MARGIN_X, 10, FONT_S, 1);
    }
    ui_hline(fb, MARGIN_X, 34, RIGHT_X - MARGIN_X, 1);

    /* 行距与首页一致（44），四行落在 90..246，上下留白也就均衡了 */
    const int row_h = 44;
    int       cy    = 90;

    for (int i = 0; i < count && i < 4; i++) {
        draw_symbol(fb, lamps[i].sym, MARGIN_X + 8, cy, 1);
        font_draw(fb, lamps[i].name, MARGIN_X + 34, cy - 12, FONT_M, 1);

        if (lamps[i].value != NULL) {
            int vw = font_text_width(lamps[i].value, FONT_M);
            font_draw(fb, lamps[i].value, RIGHT_X - vw, cy - 12, FONT_M, 1);
        }

        cy += row_h;
    }
}

/* ---------------- 语音页 ---------------- */

/* UTF-8 逐个取字符：云端回来的中文是 3 字节，不能按字节切 */
static int utf8_next(const char *p, uint32_t *cp)
{
    unsigned char c = (unsigned char)*p;
    int           n;
    uint32_t      v;

    if (c < 0x80) {
        *cp = c;
        return 1;
    }
    if ((c & 0xE0) == 0xC0) {
        n = 2;
        v = c & 0x1F;
    } else if ((c & 0xF0) == 0xE0) {
        n = 3;
        v = c & 0x0F;
    } else if ((c & 0xF8) == 0xF0) {
        n = 4;
        v = c & 0x07;
    } else {
        *cp = c;
        return 1;
    }

    for (int i = 1; i < n; i++) {
        v = (v << 6) | ((unsigned char)p[i] & 0x3F);
    }
    *cp = v;
    return n;
}

/* 按字宽折行，最多 max_lines 行；中文 24px、西文半格，靠 font_advance 给出 */
static void draw_wrapped(uint8_t *fb, const char *s, int x, int y, int max_w, int max_lines,
                         int line_h)
{
    const char *p = s;
    int         cx     = x;
    int         line   = 1;

    while (*p != '\0' && line <= max_lines) {
        uint32_t cp = 0;
        int      n  = utf8_next(p, &cp);
        int      w  = font_advance(cp, FONT_M);

        if (cx + w > x + max_w) {
            cx = x;
            y += line_h;
            line++;
            if (line > max_lines) {
                break;
            }
        }

        char one[8];
        memcpy(one, p, n);
        one[n] = '\0';
        font_draw(fb, one, cx, y, FONT_M, 1);

        cx += w;
        p += n;
    }
}

void oncall_ui_voice(uint8_t *fb, oncall_stage_e stage, const char *heard, const char *reply)
{
    /* 一个页面从头用到尾。骨架固定：
     *   6   状态行（在听 / 在想 / 在说）
     *   26  分隔线
     *   32  「你说」标签
     *   50  问题，2 行位置固定（50 / 90）
     *   122 分隔线
     *   128 回答，4 行位置固定（128 / 168 / 208 / 248）
     * 三个阶段只有文字变化，排版一动都不动 —— 屏上永远是同一页。 */
    ui_clear(fb, 1);

    const char *tag = (stage == ONCALL_STAGE_LISTEN) ? "在听"
                    : (stage == ONCALL_STAGE_THINK)  ? "在想"
                                                     : "在说";
    font_draw(fb, tag, MARGIN_X, 6, FONT_S, 1);

    /* 录音中给个实心方块：屏不发声，总得有个东西证明它真在采 */
    if (stage == ONCALL_STAGE_LISTEN) {
        ui_fill_rect(fb, RIGHT_X - 9, 7, 9, 9, 1);
    }

    ui_hline(fb, MARGIN_X, 26, RIGHT_X - MARGIN_X, 1);

    font_draw(fb, "你说", MARGIN_X, 32, FONT_S, 1);
    if (heard != NULL && heard[0] != '\0') {
        draw_wrapped(fb, heard, MARGIN_X, 50, RIGHT_X - MARGIN_X, 2, 40);
    }

    ui_hline(fb, MARGIN_X, 122, RIGHT_X - MARGIN_X, 1);

    if (reply != NULL && reply[0] != '\0') {
        draw_wrapped(fb, reply, MARGIN_X, 134, RIGHT_X - MARGIN_X, 4, 40);
    } else if (stage == ONCALL_STAGE_LISTEN) {
        /* 四根高低不齐的柱子占位，表示正在采：位置就在回答区，不另起一页 */
        static const int bars[] = {10, 22, 32, 16};
        int              x      = UI_W / 2 - 32;
        for (int i = 0; i < 4; i++) {
            ui_fill_rect(fb, x + i * 18, 200 - bars[i], 10, bars[i], 1);
        }
    } else {
        const char *wait = "正在想…";
        int         ww   = font_text_width(wait, FONT_M);
        font_draw(fb, wait, (UI_W - ww) / 2, 156, FONT_M, 1);
    }
}
