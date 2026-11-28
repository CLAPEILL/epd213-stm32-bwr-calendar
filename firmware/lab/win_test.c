/*
 * win_test.c -- 开窗（局部）刷新可行性测试，不进最终固件
 *
 * 目的：三色屏整屏刷新 24 秒，想知道"只刷一小块"能不能快。
 * 做法：先整屏刷一次当基线，再分别开两个小窗口刷新，记录各段耗时。
 *
 * 读结果：
 *   python -c "import sys;sys.path.insert(0,'tools');import push_info as P;
 *              print(P.read_words('g_t_full',1), P.read_words('g_t_win1',1), P.read_words('g_t_win2',1))"
 */
#include "epd213b.h"
#include "epd_card_hdd.h"

extern volatile uint32_t g_stage, g_err;   /* 定义在 port_f103_bare.c */
volatile uint32_t g_ref_ms;
volatile uint32_t g_draws;
volatile uint32_t g_t_full;           /* 整屏刷新耗时 */
volatile uint32_t g_t_win1;           /* 窗口1(右侧剩余容量) 耗时 */
volatile uint32_t g_t_win2;           /* 窗口2(底行温度)     耗时 */
volatile uint32_t g_win1_ok;          /* 1 = 窗口1 刷新没超时 */
volatile uint32_t g_win2_ok;

static const epd_hdd_info_t k_a = {
    "WD", "PC SN560", "SDDPNQE-1T00-1102",
    "CAPACITY", "954", "GB",
    "FREE", "4.1", "GB",
    "TEMP", "42", "C",
    "PWR ON", "4.7d", "",
    "OK", "NVMe"
};

static void draw_bw(const epd_hdd_info_t *c)
{
    epd_buf_clear();
    epd_card_hdd(EPD_CARD_BLACK, c);
}

static void draw_red(const epd_hdd_info_t *c)
{
    epd_buf_clear();
    epd_card_hdd(EPD_CARD_RED, c);
}

/* 整屏刷一次 */
static uint32_t full_update(const epd_hdd_info_t *c)
{
    uint32_t t0;

    draw_bw(c);
    epd_send_plane(EPD_PLANE_BW);
    draw_red(c);
    epd_send_plane(EPD_PLANE_RED);

    t0 = epd_port_tick_ms();
    epd_refresh();
    return epd_port_tick_ms() - t0;
}

/* 只在给定窗口内刷新 */
static uint32_t win_update(const epd_hdd_info_t *c, int x0, int y0, int x1, int y1)
{
    uint32_t t0;

    epd_partial_in();
    epd_window_set(x0, y0, x1, y1);

    draw_bw(c);
    epd_send_plane_win(EPD_PLANE_BW, x0, y0, x1, y1);
    draw_red(c);
    epd_send_plane_win(EPD_PLANE_RED, x0, y0, x1, y1);

    t0 = epd_port_tick_ms();
    epd_refresh();
    t0 = epd_port_tick_ms() - t0;
    epd_partial_out();
    return t0;
}

int main(void)
{
    epd_hdd_info_t b = k_a;
    epd_hdd_info_t c = k_a;

    g_stage = 1;
    if (epd_init()) { g_err = 1; g_stage = 99; for (;;) { } }

    /* 基线：整屏刷一次 */
    g_stage = 10;
    g_t_full = full_update(&k_a);
    g_ref_ms = g_t_full;
    epd_power_off();

    /* 窗口1：右侧 FREE 数值（横版卡片 x 128..200, y 58..82）
       面板坐标 = (103 - y, x) */
    b.alt_num = "3.8";
    g_stage = 20;
    if (epd_init()) { g_err = 2; g_stage = 98; for (;;) { } }
    g_t_win1 = win_update(&b, 21, 128, 45, 200);
    g_win1_ok = (g_t_win1 < EPD_REFRESH_TO_MS) ? 1 : 0;
    epd_power_off();

    /* 窗口2：底行右侧 TEMP（横版卡片 x 140..203, y 90..99） */
    c.alt_num = "3.8";
    c.aux_num = "47";
    g_stage = 30;
    if (epd_init()) { g_err = 3; g_stage = 97; for (;;) { } }
    g_t_win2 = win_update(&c, 4, 140, 12, 203);
    g_win2_ok = (g_t_win2 < EPD_REFRESH_TO_MS) ? 1 : 0;
    epd_power_off();

    g_draws = 3;
    g_stage = 90;
    for (;;) { }
}
