/*
 * demo_main.c -- CubeMX 工程里的用法示例
 *
 * 把 epd213b.c / epd213b.h / port_hal.c 加进工程，
 * 在 main.c 的用户代码区(USER CODE BEGIN 2)调一次 EPD_Demo() 即可。
 *
 * 注意: 整屏刷新要 24 秒左右，期间 BUSY 一直被拉低，程序是阻塞等待的。
 *       别在中断里调用本驱动的任何函数。
 */
#include "main.h"
#include "epd213b.h"

/* ---- 自检图案 ---- */
static void draw_shape(void)
{
    epd_rect(0, 0, EPD_W - 1, EPD_H - 1);      /* 外框 */
    epd_rect(1, 1, EPD_W - 2, EPD_H - 2);

    epd_fill_rect(8, 20, 44, 90);              /* 左上黑块 */

    epd_fill_rect(0, 100, EPD_W - 1, 104);     /* 中间横线 */

    for (int y = 116; y < EPD_H - 10; y++)     /* 下方竖条纹 */
        for (int x = 4; x < EPD_W - 4; x++)
            if (((x / 6) & 1) == 0) epd_pixel(x, y);
}

void EPD_Demo(void)
{
    if (epd_init() != 0) {
        /* 初始化失败: 查 3.3V/GND、FPC 方向、BUSY 极性、DC 是否接到 PA2 */
        for (;;) { }
    }

    /* 黑白平面 */
    epd_buf_clear();
    draw_shape();
    epd_send_plane(EPD_PLANE_BW);

    /* 红色平面（同一块缓冲，画完再送） */
    epd_buf_clear();
    epd_fill_rect(58, 20, EPD_W - 8, 90);      /* 右上红块 */
    epd_send_plane(EPD_PLANE_RED);

    epd_refresh();                             /* 阻塞约 24 秒 */
    epd_power_off();                           /* 断电，图像保持 */

    /* 想再刷一次:
     *   epd_power_on();
     *   ... 送两个平面 ...
     *   epd_refresh();
     *   epd_power_off();
     *
     * 长期不用想省电: epd_sleep(); 之后要重新 epd_init() 才能唤醒。
     */
}
