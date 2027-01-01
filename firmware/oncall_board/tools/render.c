/*
 * render.c — 在电脑上把四个页面渲染成 PBM，用来核对版式
 *
 * 直接复用设备端同一份 ui_frame.c / oncall_ui.c / font.c / font_cn.h，
 * 保证看到的和屏上的一致。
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

int main(void)
{
    /* 数字按方案表 1「一个数字」的口径：只有数字，不是短语 */
    static const oncall_lamp_t lamps[] = {
        {ONCALL_SYM_OK, "代码仓库", "3"},
        {ONCALL_SYM_WARN, "内网镜像", "2h"},
        {ONCALL_SYM_DOWN, "云主机", "14:02"},
        {ONCALL_SYM_UNKNOWN, "备份任务", "--"},
    };

    /* A1「现在什么情况」：汇总，异常项在前 */
    static const char *const ans_a1[] = {
        "备份正常",
        "镜像滞后 1 项",
        "磁盘 12%",
    };

    /* A2「磁盘还剩多少」：大数字 + 一句话拆两行，撑满版面 */
    static const char *const ans_a2[] = {
        "约 6 天",
        " 按当前增速",
        NULL,
    };

    oncall_home_t hd = {
        .clock      = "09:41",
        .date       = "周五 01-01",
        .batt_pct   = 78,
        .charging   = 0,
        .net_up     = 1,
        .node       = "今日 14:00 发布窗口",
        .updated    = "09:41",
        .lamps      = lamps,
        .lamp_count = 4,
    };
    oncall_ui_home(fb, &hd);
    dump_pbm("/tmp/ui_home.pbm");

    /* 充电 + 低电量 + 离线，用来验电池图标和状态文案 */
    hd.batt_pct = 23;
    hd.charging = 1;
    hd.net_up   = 0;
    hd.node     = "待配网：用涂鸦App加设备";
    hd.updated  = "--:--";
    oncall_ui_home(fb, &hd);
    dump_pbm("/tmp/ui_home_off.pbm");

    oncall_ui_alert(fb, "云主机 失联", "14:02 起 连续三次采集失败", "按确认键静音两小时");
    dump_pbm("/tmp/ui_alert.pbm");

    oncall_ui_answer(fb, "现在什么情况", NULL, -1, ans_a1, 3);
    dump_pbm("/tmp/ui_answer_a1.pbm");

    oncall_ui_answer(fb, "磁盘还剩多少", "12%", 12, ans_a2, 2);
    dump_pbm("/tmp/ui_answer_a2.pbm");

    oncall_ui_listen(fb);
    dump_pbm("/tmp/ui_listen.pbm");

    /* 语音页两种状态：识别出了原话但还没回答 / 回答已经流回来 */
    oncall_ui_voice(fb, "帮我看看磁盘还剩多少", NULL);
    dump_pbm("/tmp/ui_voice_think.pbm");

    oncall_ui_voice(fb, "帮我看看磁盘还剩多少",
                    "磁盘还剩 12%，按现在的增速大概能再撑 6 天。建议先把备份任务的临时目录清一清。");
    dump_pbm("/tmp/ui_voice_reply.pbm");

    printf("done\n");
    return 0;
}
