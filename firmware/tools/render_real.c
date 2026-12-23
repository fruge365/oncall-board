/*
 * render_real.c — 用真字模渲染三屏
 *
 * 和 render_preview.c 的区别：那边用半调色块占位只看版式，
 * 这边走的是设备上一模一样的路径（display list -> 1bpp 帧 -> 字模），
 * 所以出来的图就是屏上会显示的像素。
 */

#include <stdio.h>
#include <string.h>

#include "epd_frame.h"
#include "font.h"
#include "ui_layout.h"

static uint8_t frame[EPD_FRAME_BYTES];
static draw_op_t ops[64];
static display_list_t dl;

static int write_pbm(const char *path)
{
    FILE *fp = fopen(path, "wb");
    if (fp == NULL) {
        perror(path);
        return -1;
    }
    fprintf(fp, "P4\n%d %d\n", EPD_W, EPD_H);
    /* PBM(P4) 里 1 表示黑；我们的帧缓冲 1 表示白，所以写之前逐字节取反 */
    for (int y = 0; y < EPD_H; ++y) {
        const uint8_t *row = &frame[y * EPD_STRIDE];
        for (int i = 0; i < EPD_STRIDE; ++i) {
            uint8_t b = (uint8_t)~row[i];
            fwrite(&b, 1, 1, fp);
        }
    }
    fclose(fp);
    return 0;
}

static void emit(const board_model_t *model, int (*layout)(const board_model_t *, display_list_t *),
                 const char *name)
{
    dl_init(&dl, ops, 64);
    layout(model, &dl);
    epd_frame_clear(frame);
    epd_frame_render(&dl, frame, font_draw_to_frame, frame);
    write_pbm(name);
    printf("%s  指令 %d 条\n", name, dl.count);
}

int main(void)
{
    board_model_t model;

    memset(&model, 0, sizeof(model));
    model.hour = 14;
    model.minute = 7;
    model.month = 12;
    model.day = 19;
    strcpy(model.weekday, "周五");
    strcpy(model.note, "14:00 发布");
    model.alarm_lamp = 2;
    strcpy(model.alarm_since, "15:42");

    const char *names[4] = {"代码仓库", "内网镜像", "云主机", "备份"};
    for (int i = 0; i < 4; ++i) {
        strcpy(model.lamps[i].name, names[i]);
        model.lamps[i].state = (lamp_state_t)i;
    }
    model.lamps[0].metric = 3;
    strcpy(model.lamps[0].unit, "个");
    model.lamps[1].metric = 2;
    strcpy(model.lamps[1].unit, "天");
    model.lamps[2].metric = 12;
    strcpy(model.lamps[2].unit, "%");
    model.lamps[3].metric = 0;
    strcpy(model.lamps[3].unit, "天");

    emit(&model, ui_layout_ambient, "build/real_ambient.pbm");
    emit(&model, ui_layout_alert, "build/real_alert.pbm");

    strcpy(model.question, "磁盘还剩多少");
    strcpy(model.answer[0], "12% 约 6 天");
    strcpy(model.answer[1], "按当前增速");
    model.answer_lines = 2;
    emit(&model, ui_layout_answer, "build/real_answer.pbm");

    strcpy(model.answer[0], "备份 2:14 完成");
    strcpy(model.answer[1], "387MB 一切正常");
    model.answer_lines = 2;
    emit(&model, ui_layout_daily, "build/real_daily.pbm");

    return 0;
}
