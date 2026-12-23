/*
 * board_types.h — 值班牌数据模型
 *
 * 只放数据，不放逻辑。设备端、预览工具、测试共用这一份定义。
 */

#ifndef BOARD_TYPES_H
#define BOARD_TYPES_H

#include <stdint.h>

#define BOARD_W 400
#define BOARD_H 300
#define BOARD_LAMPS 4
#define BOARD_ANSWER_LINES 4
#define BOARD_LINE_MAX 32
#define BOARD_NAME_MAX 16

typedef enum {
    LAMP_OK = 0,       /* 实心圆 */
    LAMP_DEGRADED = 1, /* 空心圆 */
    LAMP_DOWN = 2,     /* 叉 */
    LAMP_UNKNOWN = 3   /* 问号 */
} lamp_state_t;

typedef struct {
    char name[BOARD_NAME_MAX];
    lamp_state_t state;
    int32_t metric;
    char unit[8];
} lamp_t;

typedef struct {
    uint8_t hour;
    uint8_t minute;
    uint8_t month;
    uint8_t day;
    char weekday[16]; /* 「星期三」是 9 字节，8 不够 */
    char note[BOARD_LINE_MAX];   /* 今日节点，例如 "14:00 发布" */

    lamp_t lamps[BOARD_LAMPS];

    int8_t alarm_lamp;           /* 指向告警灯位，-1 表示无 */
    char alarm_since[8];         /* 例如 "15:42" */

    char answer[BOARD_ANSWER_LINES][BOARD_LINE_MAX];
    uint8_t answer_lines;
    char question[BOARD_LINE_MAX];
} board_model_t;

#endif /* BOARD_TYPES_H */
