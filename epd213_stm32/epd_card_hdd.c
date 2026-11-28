/*
 * epd_card_hdd.c -- 硬盘信息卡渲染
 *
 * 坐标全部用横版画布（212x104），最后统一旋转进面板（104x212）。
 * 所有图元都走 put()，put() 里做两件事：层过滤 + 旋转 + 裁剪。
 * 这样同一份排版代码画两遍（黑层 / 红层），互不干扰。
 *
 * 版式（横版，无外框 / 无图标 / 无徽标）:
 *
 *    WD                                         NVMe
 *    PC SN560
 *    SDDPNQE-1T00-1102
 *   ─────────────────────────────────────────────────
 *    CAPACITY                              FREE
 *    954 GB                                4.2 GB
 *   ─────────────────────────────────────────────────
 *    PWR ON 4.7h                          TEMP 42C
 *
 * 全部是纯文字排版，只靠两条分隔线维持结构。
 * 红色只保留右上角的接口类型角标（badge_note）。
 */
#include <stddef.h>
#include "epd_card_hdd.h"
#include "epd_font.h"

/* ============================ 版式参数 ============================ */
#define EDGE_L         8                    /* 左边距 */
#define EDGE_R         (EPD_CARD_LW - 9)    /* 右边缘（含），左右各留 8px */

#define BRAND_Y        4       /* scale 2 大字 */
#define MODEL_Y        23      /* 型号第一行 */
#define MODEL2_Y       32      /* 型号第二行 */

#define DIV1_Y         44
#define DIV2_Y         86

#define LBL_Y          48      /* 两个栏目标签 */
#define VAL_Y          58      /* 左栏大数字（scale 3） */
#define VAL2_Y         66      /* 右栏数字（scale 2，与左栏底部对齐） */
#define UNIT_Y         74      /* 单位小字，与数字底部齐平 */

#define COL1_X         EDGE_L
#define COL2_X         124

#define FOOT_Y         91
#define GAP            5       /* 底行元素间距 */
#define UNIT_GAP       5       /* 数字与单位的间距 */

/* ============================ 绘制上下文 ============================ */
static int g_layer;    /* 本遍画哪一层 */
static int g_color;    /* 当前笔色 */

static void put(int x, int y)
{
    if (g_color != g_layer) return;
    if (x < 0 || x >= EPD_CARD_LW || y < 0 || y >= EPD_CARD_LH) return;
#if EPD_CARD_DIR == EPD_CARD_DIR_RIGHT_UP
    epd_pixel((EPD_W - 1) - y, x);          /* 横版 -> 面板，旋转 90 度 */
#else
    epd_pixel(y, (EPD_H - 1) - x);
#endif
}

static void fill(int x0, int y0, int x1, int y1)
{
    int x, y;
    if (x0 > x1) { int t = x0; x0 = x1; x1 = t; }
    if (y0 > y1) { int t = y0; y0 = y1; y1 = t; }
    for (y = y0; y <= y1; y++)
        for (x = x0; x <= x1; x++)
            put(x, y);
}

static void hline(int x0, int x1, int y) { fill(x0, y, x1, y); }

static void plot_cb(int x, int y, void *ctx)
{
    (void)ctx;
    put(x, y);
}

/* 画字符串，返回右边缘之后的下一个可用 x */
static int text(int x, int y, const char *s, int scale)
{
    if (!s || !*s) return x;
    if (scale < 1) scale = 1;
    {
        int adv = EPD_FONT_ADV * scale;
        int start = x;
        while (*s) { epd_glyph(*s++, x, y, scale, plot_cb, 0); x += adv; }
        /* 最后一个字符的右侧还有 1px*scale 空白，退掉 */
        return start + (x - start) - scale;
    }
}

static void text_right(int xr, int y, const char *s, int scale)
{
    if (!s || !*s) return;
    text(xr - epd_text_width(s, scale) + 1, y, s, scale);
}

static const char *T(const char *s, const char *dflt) { return s ? s : dflt; }

/* 底行右侧的小指标："TEMP" + 空格 + "42C"，返回整块文字宽度（0 = 不画） */
static int aux_width(const epd_hdd_info_t *in)
{
    int w;
    if (!in->aux_label || !*in->aux_label) return 0;
    w = epd_text_width(in->aux_label, 1);
    if (in->aux_num && *in->aux_num) {
        w += GAP + epd_text_width(in->aux_num, 1);
        if (in->aux_unit && *in->aux_unit) w += epd_text_width(in->aux_unit, 1);
    }
    return w;
}

static int aux_text(int x, int y, const epd_hdd_info_t *in)
{
    if (!in->aux_label || !*in->aux_label) return x;
    x = text(x, y, in->aux_label, 1);
    if (in->aux_num && *in->aux_num) {
        x = text(x + GAP, y, in->aux_num, 1);
        if (in->aux_unit && *in->aux_unit) x = text(x, y, in->aux_unit, 1);
    }
    return x;
}

/* ============================ 卡片 ============================ */
void epd_card_hdd(int layer, const epd_hdd_info_t *in)
{
    const epd_hdd_info_t d = {
        "HDD", "MODEL", 0,
        "CAPACITY", "0", "GB",
        "FREE", "--", "GB",
        "", "", "",
        "PWR ON", "-", "",
        "OK", ""
    };
    int x;

    if (!in) in = &d;

    g_layer = layer;

    /* ---------------- 黑层 ---------------- */
    g_color = EPD_CARD_BLACK;

    /* 品牌 + 两行型号，直接贴左边距 */
    text(COL1_X, BRAND_Y, T(in->brand, "HDD"), 2);
    text(COL1_X, MODEL_Y, T(in->model, "-"), 1);
    text(COL1_X, MODEL2_Y, in->model2, 1);

    hline(EDGE_L, EDGE_R, DIV1_Y);

    /* 左栏：主指标（数字 scale 3，单位小一号放底部） */
    text(COL1_X, LBL_Y, T(in->cap_label, "CAPACITY"), 1);
    x = text(COL1_X, VAL_Y, T(in->cap_num, "0"), 3);
    text(x + UNIT_GAP, UNIT_Y, T(in->cap_unit, "GB"), 1);

    /* 右栏：剩余容量（数字 scale 2，整体右对齐到 EDGE_R，
       数值长度变化时不会越界） */
    {
        const char *num = T(in->alt_num, "--");
        const char *unit = T(in->alt_unit, "GB");
        int wu = (unit && *unit) ? epd_text_width(unit, 1) + UNIT_GAP : 0;
        int x0 = EDGE_R - (epd_text_width(num, 2) + wu) + 1;

        /* 标签和数值都右对齐到 EDGE_R，与左栏形成左右两个视觉锚点 */
        text_right(EDGE_R, LBL_Y, T(in->alt_label, "FREE"), 1);
        x = text(x0, VAL2_Y, num, 2);
        if (wu) text(x + UNIT_GAP, UNIT_Y, unit, 1);
    }

    hline(EDGE_L, EDGE_R, DIV2_Y);

    /* 底行：左侧通电时长（标签 + 数值 + 备注），右侧温度，右对齐 */
    x = text(COL1_X, FOOT_Y, T(in->pwr_label, ""), 1) + GAP;
    if (in->pwr_value && *in->pwr_value) x = text(x, FOOT_Y, in->pwr_value, 1) + GAP;

    /* 备注只有在不撞上右侧指标时才画 */
    {
        int wa = aux_width(in);
        int limit = wa ? (EDGE_R - wa + 1 - GAP) : (EDGE_R + 1);
        if (in->pwr_note && *in->pwr_note) {
            int w = epd_text_width(in->pwr_note, 1);
            if (x + w <= limit) text(x, FOOT_Y, in->pwr_note, 1);
        }
        if (wa) aux_text(EDGE_R - wa + 1, FOOT_Y, in);
    }

    /* ---------------- 红层 ---------------- */
    g_color = EPD_CARD_RED;

    /* 右上角接口类型角标：小字，与品牌字顶部对齐，不抢视线 */
    text_right(EDGE_R, BRAND_Y + 4, T(in->badge_note, ""), 1);
}

const epd_hdd_info_t epd_hdd_demo = {
    "WD", "PC SN560", "SDDPNQE-1T00-1102",
    "CAPACITY", "954", "GB",
    "FREE", "4.2", "GB",
    "TEMP", "42", "C",
    "PWR ON", "4.4h", "",
    "OK", "NVMe"
};
