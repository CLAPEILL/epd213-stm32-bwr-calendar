/*
 * demo.c -- 用 epd213b 库画自检图案
 *
 * 图案含义（屏正放，FPC 朝下，(0,0) 在左上）:
 *   四周 2px 黑框        -> 边框/扫描范围对不对
 *   左上黑块 + 右上红块  -> 双平面数据有没有串
 *   中间横线             -> Y 方向有没有错行
 *   下方 6px 竖条纹      -> X 方向位序有没有错（错会变斜纹/糊成灰）
 *
 * 编译: startup_stm32f103xb.s + epd213b.c + port_f103_bare.c + demo.c
 */
#include "epd213b.h"

extern volatile uint32_t g_stage, g_err;
volatile uint32_t g_ref_ms;

static void draw_pattern(void)
{
    /* 外框 */
    epd_rect(0, 0, EPD_W - 1, EPD_H - 1);
    epd_rect(1, 1, EPD_W - 2, EPD_H - 2);

    /* 上半部：左边黑块，右边红块（黑块画在 BW 平面，红块画在 RED 平面） */
    epd_fill_rect(8, 20, 44, 90);

    /* 中间横线 */
    epd_fill_rect(0, 100, EPD_W - 1, 104);

    /* 下半部：竖条纹 */
    for (int y = 116; y < EPD_H - 10; y++) {
        for (int x = 4; x < EPD_W - 4; x++) {
            if (((x / 6) & 1) == 0) epd_pixel(x, y);
        }
    }
}

int main(void)
{
    g_stage = 1;
    if (epd_init()) { g_err = 1; g_stage = 99; for (;;) { } }

    g_stage = 10;
    epd_buf_clear();
    draw_pattern();
    epd_send_plane(EPD_PLANE_BW);

    g_stage = 11;
    epd_buf_clear();
    epd_fill_rect(58, 20, EPD_W - 8, 90);       /* 右上红块 */
    epd_send_plane(EPD_PLANE_RED);

    g_stage = 20;
    {
        uint32_t t0 = epd_port_tick_ms();
        if (epd_refresh()) { g_err = 2; g_stage = 98; for (;;) { } }
        g_ref_ms = epd_port_tick_ms() - t0;
    }

    epd_power_off();
    g_stage = 90;
    for (;;) { }
}
