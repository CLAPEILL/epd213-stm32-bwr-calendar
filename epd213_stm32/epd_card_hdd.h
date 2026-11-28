/*
 * epd_card_hdd.h -- 硬盘信息卡（仿硬盘铭牌/系统信息卡的标签排版）
 *
 * 画布是横版 212x104（= 面板 104x212 转 90 度），内容按横版坐标写，
 * 输出时自动旋转进面板坐标系，所以屏要横着放。
 *
 *   EPD_CARD_DIR_RIGHT_UP : 横放时 FPC 在右侧（默认）
 *   EPD_CARD_DIR_LEFT_UP  : 横放时 FPC 在左侧
 *
 * 版式:
 *
 *   WD                                    NVMe
 *   PC SN560
 *   SDDPNQE-1T00-1102
 *   ─────────────────────────────────────────
 *   CAPACITY                          FREE
 *   954 GB                            4.2 GB
 *   ─────────────────────────────────────────
 *   PWR ON 4.7h                      TEMP 42C
 *
 * 四个指标：容量（主）、剩余（次）、通电时长（底左）、温度（底右）。
 *
 * 用法（每次整屏更新）:
 *   epd_init();
 *   epd_buf_clear(); epd_card_hdd(EPD_CARD_BLACK, &info); epd_send_plane(EPD_PLANE_BW);
 *   epd_buf_clear(); epd_card_hdd(EPD_CARD_RED,   &info); epd_send_plane(EPD_PLANE_RED);
 *   epd_refresh(); epd_power_off();
 *
 * 数据是普通的 C 字符串，接真实 SMART 数据时把它们换成变量拼出来的字符串即可。
 */
#ifndef EPD_CARD_HDD_H
#define EPD_CARD_HDD_H

#include "epd213b.h"

/* 画布尺寸：横版 */
#define EPD_CARD_LW   EPD_H     /* 212 */
#define EPD_CARD_LH   EPD_W     /* 104 */

#define EPD_CARD_DIR_RIGHT_UP   1
#define EPD_CARD_DIR_LEFT_UP    0
#ifndef EPD_CARD_DIR
#define EPD_CARD_DIR  EPD_CARD_DIR_RIGHT_UP
#endif

/* 两个绘制层，对应两块显存：黑层和红层 */
#define EPD_CARD_BLACK  0
#define EPD_CARD_RED    1

typedef struct {
    const char *brand;       /* 品牌，如 "HITACHI" */
    const char *model;       /* 型号第一段（≤15 字符），如 "PC SN560" */
    const char *model2;      /* 型号第二段（≤17 字符，可 NULL），如 "SDDPNQE-1T00-1102" */

    const char *cap_label;   /* 容量标签，如 "CAPACITY" */
    const char *cap_num;     /* 容量数字，如 "500"    */
    const char *cap_unit;    /* 容量单位，如 "GB"     */

    const char *alt_label;   /* 右栏标签，如 "FREE" */
    const char *alt_num;     /* "4.2"  */
    const char *alt_unit;    /* "GB"   */

    const char *aux_label;   /* 底行右侧小指标，如 "TEMP"（可 NULL/空串） */
    const char *aux_num;     /* "42" */
    const char *aux_unit;    /* "C"  */

    const char *pwr_label;   /* "PWR ON" */
    const char *pwr_value;   /* "1.4y"   */
    const char *pwr_note;    /* "12341h" */

    const char *status;      /* 红色徽标里的字，如 "OK" */
    const char *badge_note;  /* 底部右侧红字，如 "8/11" */
} epd_hdd_info_t;

/* 画一层；调用前先 epd_buf_clear() */
void epd_card_hdd(int layer, const epd_hdd_info_t *in);

/* 示例数据（就是截图里那块日立盘） */
extern const epd_hdd_info_t epd_hdd_demo;

#endif /* EPD_CARD_HDD_H */
