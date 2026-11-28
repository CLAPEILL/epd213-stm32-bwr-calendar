/*
 * epd_live.h -- 上位机与固件共用的"日历数据"结构体
 *
 * 数据通路：PC 通过 ST-Link 的 SWD 把这块结构体直接写进 STM32 的 RAM，
 * 固件轮询 ver，发现变化就整屏重画一次（三色整屏约 24 秒）。
 * 不占用串口，也不用额外接线。
 *
 * 字段都是 UTF-8 字符串，排版在固件里做（字库见 epd_cjk_font.h）。
 *
 * 二进制布局（小端，共 128 字节）必须和 tools/push_info.py 的 struct 格式一致：
 *   <II 8s 16s 8s 20s 32s 24s I
 */
#ifndef EPD_LIVE_H
#define EPD_LIVE_H

#include <stdint.h>

#define LIVE_MAGIC   0x4550444Cu        /* 'EPDL' */

/* flags */
#define LIVE_F_WEEKEND  0x01            /* 周末：星期几画红色 */

typedef struct {
    uint32_t magic;                     /* 必须等于 LIVE_MAGIC，否则忽略 */
    uint32_t ver;                       /* 版本号，变了就重画 */

    char year[8];                       /* 公历年，如 "2026" */
    char month[16];                     /* 公历月，如 "十一月"（进红块） */

    char day[8];                        /* 日，如 "28" */
    char wday[20];                      /* 星期，如 "星期六" */
    char lunar[32];                     /* 农历，如 "农历十月二十" */
    char loc[24];                       /* 位置，如 "北京" */

    uint32_t flags;                     /* LIVE_F_xxx */
} live_info_t;

#endif /* EPD_LIVE_H */
