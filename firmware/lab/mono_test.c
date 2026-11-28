/*
 * mono_test.c -- 黑白快速刷新可行性测试
 *
 * 1) 三色全刷一次（清掉红像素，给后面留干净底）
 * 2) 单色全刷：看能不能 2 秒级
 * 3) 单色局刷：改一个数字，看能不能 0.3 秒级
 *
 * 读结果: python -c "import sys;sys.path.insert(0,'tools');import push_info as P;
 *         print(P.read_words('g_t_clear',1), P.read_words('g_t_mono',1), P.read_words('g_t_part',1))"
 */
#include "epd213b.h"
#include "epd_card_hdd.h"

extern volatile uint32_t g_stage, g_err;
volatile uint32_t g_ref_ms, g_draws;
volatile uint32_t g_t_clear, g_t_mono, g_t_part;
volatile uint32_t g_mono_err, g_part_err;

static const epd_hdd_info_t k_a = {
    "WD", "PC SN560", "SDDPNQE-1T00-1102",
    "CAPACITY", "954", "GB",
    "FREE", "4.1", "GB",
    "TEMP", "42", "C",
    "PWR ON", "4.7d", "",
    "OK", "NVMe"
};

/* 黑白模式下：黑层和红层都画进同一块缓冲（红字变黑字） */
static void draw_mono(const epd_hdd_info_t *c)
{
    epd_buf_clear();
    epd_card_hdd(EPD_CARD_BLACK, c);
    epd_card_hdd(EPD_CARD_RED, c);
}

int main(void)
{
    uint32_t t0;
    epd_hdd_info_t b = k_a;

    g_stage = 1;

    /* ---------- 1. 三色全刷：把红像素清掉 ---------- */
    if (epd_init()) { g_err = 1; g_stage = 99; for (;;) { } }
    epd_buf_clear();
    epd_send_plane(EPD_PLANE_BW);
    epd_buf_clear();
    epd_send_plane(EPD_PLANE_RED);
    t0 = epd_port_tick_ms();
    epd_refresh();
    g_t_clear = epd_port_tick_ms() - t0;
    epd_power_off();

    /* ---------- 2. 单色全刷 ---------- */
    g_stage = 10;
    g_mono_err = epd_mono_init(0);
    if (g_mono_err) { g_stage = 98; for (;;) { } }
    draw_mono(&k_a);
    epd_send_mono(0);                 /* 0x10 上一帧 */
    epd_send_mono(1);                 /* 0x13 当前帧 */
    t0 = epd_port_tick_ms();
    epd_refresh();
    g_t_mono = epd_port_tick_ms() - t0;
    epd_power_off();

    /* ---------- 3. 单色局刷：只改右侧剩余容量 ---------- */
    g_stage = 20;
    g_part_err = epd_mono_init(1);
    if (g_part_err) { g_stage = 97; for (;;) { } }
    b.alt_num = "3.8";
    draw_mono(&b);
    epd_partial_in();                 /* 0x91 */
    epd_window_set(21, 128, 45, 200); /* 横版 x128..200 y58..82 -> 面板 (21..45, 128..200) */
    epd_send_plane_win(EPD_PLANE_RED, 21, 128, 45, 200);   /* 0x13 只是窗口内数据 */
    epd_partial_out();                /* 0x92 */
    t0 = epd_port_tick_ms();
    epd_refresh();
    g_t_part = epd_port_tick_ms() - t0;
    epd_power_off();

    g_ref_ms = g_t_part;
    g_draws = 3;
    g_stage = 90;
    for (;;) { }
}
