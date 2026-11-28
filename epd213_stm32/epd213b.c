/*
 * epd213b.c -- 2.13" 104x212 三色墨水屏驱动（IL0373 兼容），MCU 无关
 *
 * 时序全部对着官方 EPD_2in13b_V3 驱动核对过，并在真机上跑通：
 *   复位 -> 0x04 上电 -> 0x00/0x61/0x50/0x11 配置
 *   -> 0x10 送黑白平面 / 0x13 送红平面 -> 0x12 刷新(约24秒) -> 0x02 断电
 */
#include "epd213b.h"

uint8_t epd_buf[EPD_PLANE_SIZE];

/* ---------------- 底层 ---------------- */
static void cmd(uint8_t c)
{
    epd_port_dc(0);
    epd_port_cs(0);
    epd_port_spi_write(&c, 1);
    epd_port_cs(1);
}

static void dat(const uint8_t *p, uint32_t n)
{
    epd_port_dc(1);
    epd_port_cs(0);
    epd_port_spi_write(p, n);
    epd_port_cs(1);
}

static void dat1(uint8_t v) { dat(&v, 1); }

static int busy_is_idle(void)
{
#if EPD_BUSY_IDLE_HIGH
    return epd_port_busy_raw();
#else
    return !epd_port_busy_raw();
#endif
}

static uint32_t wait_idle(uint32_t to_ms)
{
    uint32_t t0 = epd_port_tick_ms();
    while (!busy_is_idle()) {
        if ((epd_port_tick_ms() - t0) > to_ms) return 1;
    }
    return 0;
}

static void hw_reset(void)
{
    epd_port_rst(1); epd_port_delay_ms(20);
    epd_port_rst(0); epd_port_delay_ms(10);
    epd_port_rst(1); epd_port_delay_ms(100);   /* 等内部 LDO 稳定 */
}

/* ---------------- 给 epd213b_mono.c 用的底层接口 ---------------- */
void     epd_cmd_raw(uint8_t c)              { cmd(c); }
void     epd_dat_raw(const uint8_t *p, uint32_t n) { dat(p, n); }
void     epd_hw_reset_raw(void)              { hw_reset(); }
uint32_t epd_wait_idle_raw(uint32_t to_ms)   { return wait_idle(to_ms); }

/* ---------------- 初始化 ---------------- */
uint32_t epd_init(void)
{
    epd_port_init();
    epd_port_cs(1);
    epd_port_dc(1);

    hw_reset();
    if (wait_idle(5000))  return 1;             /* 复位后应很快空闲 */

    cmd(0x04);                                   /* Power ON: 打开板载升压 */
    if (wait_idle(5000))  return 2;

    {
        static const uint8_t psr[2] = { 0x0F, 0x89 };   /* LUT 取 OTP + 升压参数 */
        cmd(0x00); dat(psr, 2);
    }
    {
        static const uint8_t tres[4] = { EPD_W, 0x00, EPD_H & 0xFF, EPD_H >> 8 };
        cmd(0x61); dat(tres, 4);
    }
    cmd(0x50); dat1(0x77);                        /* VCOM / 数据间隔 */
    cmd(0x11); dat1(EPD_DATA_ENTRY);              /* 扫描方向 */

    return 0;                                     /* 结束时屏仍上电 */
}

void epd_power_on(void)  { cmd(0x04); }
void epd_power_off(void) { cmd(0x02); }
void epd_sleep(void)     { cmd(0x07); dat1(0xA5); }

/* ---------------- 送图 ---------------- */
void epd_send_plane(int plane)
{
    uint8_t row[EPD_STRIDE];

    cmd(plane ? 0x13 : 0x10);                     /* 0x10 黑白, 0x13 红 */

    epd_port_dc(1);
    epd_port_cs(0);
    for (int y = 0; y < EPD_H; y++) {
        const uint8_t *src = &epd_buf[(uint32_t)y * EPD_STRIDE];
        for (int i = 0; i < EPD_STRIDE; i++) row[i] = (uint8_t)~src[i];
        epd_port_spi_write(row, EPD_STRIDE);
    }
    epd_port_cs(1);
}

uint32_t epd_refresh(void)
{
    cmd(0x12);                                    /* DISPLAY REFRESH */
    epd_port_delay_ms(5);                         /* 等它把 BUSY 拉起来 */
    return wait_idle(EPD_REFRESH_TO_MS);
}

/* ---------------- 开窗（局部）刷新 ----------------
 * 0x91 PARTIAL IN  -> 0x90 窗口(7字节) -> 送窗口内数据 -> 0x12 -> 0x92 PARTIAL OUT
 * 窗口外的显存（控制器 RAM）和屏幕内容都保持不动，靠双稳态维持。
 */
void epd_partial_in(void)  { cmd(0x91); }
void epd_partial_out(void) { cmd(0x92); }

void epd_window_set(int x0, int y0, int x1, int y1)
{
    uint8_t w[7];
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > EPD_W - 1) x1 = EPD_W - 1;
    if (y1 > EPD_H - 1) y1 = EPD_H - 1;
    x0 &= ~7;                                     /* 起点补到字节边界 */
    x1 |= 7;                                      /* 终点补到字节末位 */
    if (x1 > EPD_W - 1) x1 = EPD_W - 1;

    w[0] = (uint8_t)(x0 & 0xFF);
    w[1] = (uint8_t)(x1 & 0xFF);
    w[2] = (uint8_t)((y0 >> 8) & 0xFF);
    w[3] = (uint8_t)(y0 & 0xFF);
    w[4] = (uint8_t)((y1 >> 8) & 0xFF);
    w[5] = (uint8_t)(y1 & 0xFF);
    w[6] = 0x01;
    cmd(0x90); dat(w, 7);
}

void epd_send_plane_win(int plane, int x0, int y0, int x1, int y1)
{
    uint8_t row[EPD_STRIDE];
    int bx0, bx1, y;

    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > EPD_W - 1) x1 = EPD_W - 1;
    if (y1 > EPD_H - 1) y1 = EPD_H - 1;
    bx0 = x0 >> 3;
    bx1 = x1 >> 3;

    cmd(plane ? 0x13 : 0x10);
    epd_port_dc(1);
    epd_port_cs(0);
    for (y = y0; y <= y1; y++) {
        const uint8_t *src = &epd_buf[(uint32_t)y * EPD_STRIDE];
        int i;
        for (i = bx0; i <= bx1; i++) row[i - bx0] = (uint8_t)~src[i];
        epd_port_spi_write(row, (uint32_t)(bx1 - bx0 + 1));
    }
    epd_port_cs(1);
}

/* ---------------- 绘图 ---------------- */
void epd_buf_clear(void)
{
    for (uint32_t i = 0; i < EPD_PLANE_SIZE; i++) epd_buf[i] = 0;
}

void epd_pixel(int x, int y)
{
    if (x < 0 || x >= EPD_W || y < 0 || y >= EPD_H) return;
    epd_buf[(uint32_t)y * EPD_STRIDE + (x >> 3)] |= (uint8_t)(0x80u >> (x & 7));
}

/* 反白用：把像素清 0（红块里抠白字，红层这块不画就是纸色） */
void epd_pixel_clr(int x, int y)
{
    if (x < 0 || x >= EPD_W || y < 0 || y >= EPD_H) return;
    epd_buf[(uint32_t)y * EPD_STRIDE + (x >> 3)] &= (uint8_t)~(0x80u >> (x & 7));
}

void epd_hline(int x0, int x1, int y)
{
    if (x1 < x0) { int t = x0; x0 = x1; x1 = t; }
    for (int x = x0; x <= x1; x++) epd_pixel(x, y);
}

void epd_vline(int x, int y0, int y1)
{
    if (y1 < y0) { int t = y0; y0 = y1; y1 = t; }
    for (int y = y0; y <= y1; y++) epd_pixel(x, y);
}

void epd_rect(int x0, int y0, int x1, int y1)
{
    epd_hline(x0, x1, y0);
    epd_hline(x0, x1, y1);
    epd_vline(x0, y0, y1);
    epd_vline(x1, y0, y1);
}

void epd_fill_rect(int x0, int y0, int x1, int y1)
{
    for (int y = y0; y <= y1; y++) epd_hline(x0, x1, y);
}

void epd_bitmap(int x, int y, int w, int h, const uint8_t *bmp)
{
    int stride = (w + 7) / 8;
    for (int j = 0; j < h; j++) {
        for (int i = 0; i < w; i++) {
            uint8_t b = bmp[j * stride + (i >> 3)];
            if (b & (uint8_t)(0x80u >> (i & 7))) epd_pixel(x + i, y + j);
        }
    }
}
