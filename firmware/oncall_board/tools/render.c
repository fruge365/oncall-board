/*
 * render.c — 在电脑上把每个页面渲染成 PBM，用来核对版式
 *
 * 直接复用设备端同一份 ui_frame.c / oncall_ui.c / font.c / font_cn.h，
 * 保证看到的和屏上的一致。
 *
 * 注意：这里的样本值要和「真机当前的真实状态」对齐（时间、电量、
 * 哪几项有数据），否则预览出来是另一套画面，等于白看。
 */

#include <stdio.h>
#include <string.h>

#include "oncall_ui.h"
#include "ui_frame.h"

static uint8_t fb[UI_FRAME_BYTES];

/* 帧是 LSB-first 1=白，PBM 要 MSB-first 1=黑，这里逐位换过来 */
static void dump_pbm(const char *path)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL) {
        return;
    }
    fprintf(f, "P4\n%d %d\n", UI_W, UI_H);
    for (int y = 0; y < UI_H; y++) {
        for (int x = 0; x < UI_W; x += 8) {
            uint8_t b = 0;
            for (int i = 0; i < 8; i++) {
                int     px    = x + i;
                uint8_t v     = fb[y * UI_STRIDE + (px >> 3)];
                int     black = !((v >> (px & 7)) & 1);
                if (black) {
                    b |= (uint8_t)(0x80u >> i);
                }
            }
            fputc(b, f);
        }
    }
    fclose(f);
}

/* 和设备端一样：四个灯位的值是可变缓冲，云主机那格由探测结果决定 */
static char v_repo[8]   = "--";
static char v_mirror[8] = "--";
static char v_host[8]   = "在线";
static char v_backup[8] = "--";

static oncall_lamp_t lamps[] = {
    {ONCALL_SYM_UNKNOWN, "代码仓库", v_repo},
    {ONCALL_SYM_UNKNOWN, "内网镜像", v_mirror},
    {ONCALL_SYM_OK, "云主机", v_host},
    {ONCALL_SYM_UNKNOWN, "备份任务", v_backup},
};

int main(void)
{
    oncall_home_t hd = {
        .clock      = "23:12",
        .date       = "周五 01-01",
        .batt_pct   = 93,
        .charging   = 0,
        .net_up     = 1,
        .node       = "今日 14:00 发布窗口",
        .updated    = "23:12",
        .lamps      = lamps,
        .lamp_count = 4,
    };
    oncall_ui_home(fb, &hd);
    dump_pbm("/tmp/ui_home.pbm");

    /* 电量边界：三位数 100%、个位数 8%、充电中 */
    hd.batt_pct = 100;
    hd.charging = 1;
    oncall_ui_home(fb, &hd);
    dump_pbm("/tmp/ui_home_100.pbm");

    hd.batt_pct = 8;
    hd.charging = 1;
    oncall_ui_home(fb, &hd);
    dump_pbm("/tmp/ui_home_8.pbm");

    /* 云主机真的探测失败时的样子 */
    hd.batt_pct     = 93;
    hd.charging     = 0;
    snprintf(v_host, sizeof(v_host), "%s", "失联");
    lamps[2].sym = ONCALL_SYM_DOWN;
    oncall_ui_home(fb, &hd);
    dump_pbm("/tmp/ui_home_down.pbm");

    /* 离线（未配网）：设备自己没网就不再探测云主机，那格必须是 --
     * 而不是「失联」——失联说的是对面挂了，不是我们连不上 */
    snprintf(v_host, sizeof(v_host), "%s", "--");
    lamps[2].sym = ONCALL_SYM_UNKNOWN;
    hd.net_up  = 0;
    hd.node    = "待配网：用涂鸦应用加设备";
    hd.updated = "--:--";
    oncall_ui_home(fb, &hd);
    dump_pbm("/tmp/ui_home_off.pbm");

    hd.net_up  = 1;
    hd.node    = "今日 14:00 发布窗口";
    hd.updated = "23:12";

    oncall_ui_alert(fb, "云主机 失联", "刚刚探测失败，正在重试", "按上下键返回");
    dump_pbm("/tmp/ui_alert.pbm");

    oncall_ui_alert(fb, "暂无异常", "四项指标都在阈值内", "按上下键返回");
    dump_pbm("/tmp/ui_alert_ok.pbm");

    /* 状态明细：云主机在线时 */
    snprintf(v_host, sizeof(v_host), "%s", "在线");
    lamps[2].sym = ONCALL_SYM_OK;
    oncall_ui_status(fb, "系统状态 · 3 项未采集", lamps, 4);
    dump_pbm("/tmp/ui_status.pbm");

    /* 状态明细：云主机失联时 */
    snprintf(v_host, sizeof(v_host), "%s", "失联");
    lamps[2].sym = ONCALL_SYM_DOWN;
    oncall_ui_status(fb, "系统状态 · 1 项异常", lamps, 4);
    dump_pbm("/tmp/ui_status_down.pbm");

    oncall_ui_voice(fb, ONCALL_STAGE_LISTEN, NULL, NULL);
    dump_pbm("/tmp/ui_listen.pbm");

    oncall_ui_voice(fb, ONCALL_STAGE_THINK, "云主机现在什么情况", NULL);
    dump_pbm("/tmp/ui_voice_think.pbm");

    oncall_ui_voice(fb, ONCALL_STAGE_SPEAK, "云主机现在什么情况",
                    "云主机在线，8081 端口刚探测通过。代码仓库和备份任务还没接数据源，暂时显示 --。");
    dump_pbm("/tmp/ui_voice_reply.pbm");

    printf("done\n");
    return 0;
}
