/*
 * ui_layout.h — 版式计算
 *
 * 输入数据模型，输出绘制指令。纯函数，不碰硬件，可在电脑上跑。
 */

#ifndef UI_LAYOUT_H
#define UI_LAYOUT_H

#include "hal.h"
#include "board_types.h"

/* 常驻页：时间、日期、今日节点、四个灯位 */
int ui_layout_ambient(const board_model_t *model, display_list_t *dl);

/* 告警页：整屏反白，写清哪台、什么问题、从几点开始 */
int ui_layout_alert(const board_model_t *model, display_list_t *dl);

/* 问答页：问题 + 最多四行答案 */
int ui_layout_answer(const board_model_t *model, display_list_t *dl);

/* 早报页：与问答页同构，标题换成“夜班报告” */
int ui_layout_daily(const board_model_t *model, display_list_t *dl);

/* 中文按 1 格、西文按半格估算宽度，单位是像素 */
int text_px_width(const char *text, uint8_t font);

#endif /* UI_LAYOUT_H */
