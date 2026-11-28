/*
 * epd_card_cal.c -- 日历卡片排版
 *
 * 坐标全用横版画布（212x104），最后统一旋转进面板（104x212）。
 * 所有图元都走 put()：层过滤 + 旋转 + 裁剪，所以同一份排版代码
 * 画两遍（黑层/红层）互不干扰。
 *
 * 版式:
 *
 *   ┌──────┐
 *   │十一月│ 2026                    北京
 *   └──────┘────────────────────────────────
 *   28                星期六
 *                     农历十月二十
 *
 * 字号层级：60px 数字 > 20px 星期 > 17px 农历/年月/地点。
 * 数字用 epd_fs_num60 的 1:1 光栅字形，不是 6x8 字模放大 4 倍
 * （放大出来是 4x4 的方块，笔画全是台阶）。
 */
#include <stddef.h>
#include "epd_card_cal.h"
#include "epd_fontset.h"
#include "epd_fonts_data.h"

/* ============================ 版式参数 ============================ */
#define EDGE_L         8
#define EDGE_R         (EPD_CARD_LW - 8)     /* 204，右边界本身 */

#define CHIP_X         EDGE_L
#define CHIP_TOP       4
#define CHIP_BOT       27
#define CHIP_BASE      22       /* 块内文字基线 */
#define CHIP_PAD       7

#define TOP_Y          21       /* 顶栏年份 / 地点基线 */
#define RULE_Y         33

#define DAY_X          8
#define DAY_BASE       91       /* 数字基线，墨迹落在 45..92 */

#define COL_X          92       /* 右侧文字栏左沿 */
#define WDAY_BASE      63
#define LUNAR_BASE     90

/* ============================ 绘制上下文 ============================ */
static int g_layer;     /* 正在画哪一层 */
static int g_color;     /* 本层要画的颜色 */
static int g_knock;     /* 1 = 反白（清除像素而不是置位） */

static void put(int x, int y)
{
    int px, py;

    if (g_color != g_layer) return;
    if (x < 0 || x >= EPD_CARD_LW || y < 0 || y >= EPD_CARD_LH) return;

#if EPD_CARD_DIR == EPD_CARD_DIR_RIGHT_UP
    px = (EPD_W - 1) - y;   /* 横版 -> 面板，旋转 90 度 */
    py = x;
#else
    px = y;
    py = (EPD_H - 1) - x;
#endif
    if (g_knock) epd_pixel_clr(px, py);
    else         epd_pixel(px, py);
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

static void plot_cb(int x, int y, void *ctx)
{
    (void)ctx;
    put(x, y);
}

static int text(const epd_fontset_t *fs, int x, int base, const char *s)
{
    if (!s || !*s) return x;
    return epd_fs_text(fs, x, base, s, 1, plot_cb, 0);
}

static int text_right(const epd_fontset_t *fs, int xr, int base, const char *s)
{
    if (!s || !*s) return xr;
    return text(fs, xr - epd_fs_width(fs, s, 1) + 1, base, s);
}

/* ============================ 卡片 ============================ */
void epd_card_cal(int layer, const epd_cal_info_t *in)
{
    const epd_cal_info_t d = {
        "2026", "十一月", "28", "星期六", "农历十月二十", "北京", 1
    };
    int chip_x1;

    if (!in) in = &d;
    g_layer = layer;
    g_knock = 0;

    /* ---------------- 黑层 ---------------- */
    g_color = EPD_CARD_BLACK;

    /* 顶栏：年份跟在月份块右侧，地点右对齐 */
    chip_x1 = CHIP_X + epd_fs_width(&epd_fs_zh20, in->month, 1) + CHIP_PAD * 2 - 1;
    text(&epd_fs_zh17, chip_x1 + 10, TOP_Y, in->year);
    text_right(&epd_fs_zh17, EDGE_R, TOP_Y, in->loc);

    fill(EDGE_L, RULE_Y, EDGE_R, RULE_Y);

    /* 日期：整屏唯一的大字 */
    text(&epd_fs_num60, DAY_X, DAY_BASE, in->day);

    /* 工作日：星期走黑层；周末由红层覆盖 */
    if (!in->weekend) text(&epd_fs_zh20, COL_X, WDAY_BASE, in->wday);

    /* 农历：宽度超了就往左收，保证不越右边 */
    {
        int w = epd_fs_width(&epd_fs_zh17, in->lunar, 1);
        int x = COL_X;
        if (x + w - 1 > EDGE_R) x = EDGE_R - w + 1;
        if (x < COL_X - 8) x = COL_X;      /* 实在放不下就让它溢出裁掉 */
        text(&epd_fs_zh17, x, LUNAR_BASE, in->lunar);
    }

    /* ---------------- 红层 ---------------- */
    g_color = EPD_CARD_RED;

    /* 月份块：实心红 */
    fill(CHIP_X, CHIP_TOP, chip_x1, CHIP_BOT);

    /* 块内反白：把字形像素从红块里挖掉 —— 红层不画就是纸色，
       黑层本来也没画这块，于是得到白字红底。 */
    g_knock = 1;
    text(&epd_fs_zh20, CHIP_X + CHIP_PAD, CHIP_BASE, in->month);
    g_knock = 0;

    if (in->weekend) text(&epd_fs_zh20, COL_X, WDAY_BASE, in->wday);
}

const epd_cal_info_t epd_cal_demo = {
    "2026", "十一月", "28", "星期六", "农历十月二十", "北京", 1
};
