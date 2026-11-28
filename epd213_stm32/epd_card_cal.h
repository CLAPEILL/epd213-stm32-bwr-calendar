/*
 * epd_card_cal.h -- 日历卡片（年月日 + 星期 + 农历 + 位置）
 *
 * 画布是横版 212x104（面板 104x212 转 90 度），屏要横放、FPC 在右。
 *
 * 版式（三档字号撑层级，红块做识别）:
 *
 *   ┌──────┐
 *   │十一月│ 2026                    北京
 *   └──────┘────────────────────────────────
 *   28                星期六
 *                     农历十月二十
 *
 *   红块 = 公历月份，17px 反白；
 *   28   = 60px 粗体数字，整屏唯一的主角；
 *   星期六 = 20px 红色（周末才红，工作日走黑）；
 *   农历 = 17px 灰色观感（墨水屏只有黑，靠字号弱化）。
 */
#ifndef EPD_CARD_CAL_H
#define EPD_CARD_CAL_H

#include "epd213b.h"

#define EPD_CARD_LW   EPD_H     /* 212 */
#define EPD_CARD_LH   EPD_W     /* 104 */

#define EPD_CARD_DIR_RIGHT_UP   1
#define EPD_CARD_DIR_LEFT_UP    0
#ifndef EPD_CARD_DIR
#define EPD_CARD_DIR  EPD_CARD_DIR_RIGHT_UP
#endif

/* 两个绘制层，对应两块显存 */
#define EPD_CARD_BLACK  0
#define EPD_CARD_RED    1

typedef struct {
    const char *year;      /* 公历年，如 "2026" */
    const char *month;     /* 公历月，如 "十一月"（中文，进红块） */
    const char *day;       /* 日，如 "28"（只放数字，字号由排版决定） */
    const char *wday;      /* 星期，如 "星期六" */
    const char *lunar;     /* 农历，如 "农历十月二十"（建议 <= 6 字） */
    const char *loc;       /* 位置，如 "北京" */
    int         weekend;   /* 非 0: 星期几走红层 */
} epd_cal_info_t;

/* 画一层；调用前先 epd_buf_clear() */
void epd_card_cal(int layer, const epd_cal_info_t *in);

/* 内置示例 */
extern const epd_cal_info_t epd_cal_demo;

#endif /* EPD_CARD_CAL_H */
