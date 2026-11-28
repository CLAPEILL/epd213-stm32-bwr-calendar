/*
 * card_demo.c -- 把硬盘信息卡画到屏上（横版，212x104）
 *
 * 屏横着放，FPC 在右侧时读起来是正的。
 *
 * 编译: startup_stm32f103xb.s + epd213b.c + epd_font.c + epd_card_hdd.c
 *       + port_f103_bare.c + card_demo.c
 */
#include "epd213b.h"
#include "epd_card_hdd.h"

extern volatile uint32_t g_stage, g_err;
volatile uint32_t g_ref_ms;

int main(void)
{
    g_stage = 1;
    if (epd_init()) { g_err = 1; g_stage = 99; for (;;) { } }

    /* 黑层：边框、文字、大数字 */
    g_stage = 10;
    epd_buf_clear();
    epd_card_hdd(EPD_CARD_BLACK, &epd_hdd_demo);
    epd_send_plane(EPD_PLANE_BW);

    /* 红层：状态徽标 + 右下角红字 */
    g_stage = 11;
    epd_buf_clear();
    epd_card_hdd(EPD_CARD_RED, &epd_hdd_demo);
    epd_send_plane(EPD_PLANE_RED);

    /* 整屏刷新，约 24 秒，期间不能断电 */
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
