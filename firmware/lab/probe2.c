/*
 * probe2.c -- 验证 BUSY 极性假设：高=空闲 / 低=忙
 *
 * 流程: 复位 -> 等 BUSY 变高(空闲) -> UC8151 初始化 -> 送图案 -> 0x20
 *       -> 每 20ms 采一点, 采 30 秒 (1500 点)
 *
 * 若假设成立, 波形应该是: 高......(一大段低, 15~20秒)......高
 * 解读:
 *   g_t_low  = 发 0x20 后多久 BUSY 拉低(=开始刷新)
 *   g_t_high = BUSY 重新变高(=刷新结束, 即整屏刷新耗时)
 */
#include <stdint.h>

#define RCC_CR        (*(volatile uint32_t *)0x40021000u)
#define RCC_CFGR      (*(volatile uint32_t *)0x40021004u)
#define RCC_APB2ENR   (*(volatile uint32_t *)0x40021018u)
#define FLASH_ACR     (*(volatile uint32_t *)0x40022000u)

#define GPIOA_CRL     (*(volatile uint32_t *)0x40010800u)
#define GPIOA_IDR     (*(volatile uint32_t *)0x40010808u)
#define GPIOA_ODR     (*(volatile uint32_t *)0x4001080Cu)
#define GPIOA_BSRR    (*(volatile uint32_t *)0x40010810u)
#define GPIOA_BRR     (*(volatile uint32_t *)0x40010814u)

#define SPI1_CR1      (*(volatile uint32_t *)0x40013000u)
#define SPI1_SR       (*(volatile uint32_t *)0x40013008u)
#define SPI1_DR8      (*(volatile uint8_t  *)0x4001300Cu)

#define STK_CTRL      (*(volatile uint32_t *)0xE000E010u)
#define STK_LOAD      (*(volatile uint32_t *)0xE000E014u)
#define STK_VAL       (*(volatile uint32_t *)0xE000E018u)

#define EPD_W        122
#define EPD_H        250
#define EPD_STRIDE   ((EPD_W + 7) / 8)
#define SPI_BR       3            /* /16 -> 4.5MHz */

volatile uint32_t g_stage  = 0;
volatile uint32_t g_ticks  = 0;
volatile uint32_t g_t_ready = 0;   /* 复位后多久空闲 */
volatile uint32_t g_t_low   = 0xFFFF;  /* 发 0x20 后多久开始忙 */
volatile uint32_t g_t_high  = 0xFFFF;  /* 多久忙完 */
volatile uint32_t g_nlow    = 0;       /* 低电平采样点数 */
volatile uint8_t  g_trace[1500];

void SysTick_Handler(void) { g_ticks++; }
void HardFault_Handler(void) { g_stage = 0xDEAD; for (;;) { } }

static void delay_ms(uint32_t ms)
{
    uint32_t t = g_ticks;
    while ((g_ticks - t) < ms) { }
}

#define CS_L()   (GPIOA_BRR  = (1u << 4))
#define CS_H()   (GPIOA_BSRR = (1u << 4))
#define DC_CMD() (GPIOA_BRR  = (1u << 2))
#define DC_DAT() (GPIOA_BSRR = (1u << 2))
#define RST_L()  (GPIOA_BRR  = (1u << 1))
#define RST_H()  (GPIOA_BSRR = (1u << 1))
#define BUSY()   ((GPIOA_IDR >> 3) & 1u)

static void clock_72mhz(void)
{
    uint32_t n = 0;
    RCC_CR |= (1u << 16);
    while (!(RCC_CR & (1u << 17))) { if (++n > 2000000u) break; }
    FLASH_ACR = (FLASH_ACR & ~7u) | 2u;
    if (RCC_CR & (1u << 17)) {
        uint32_t cfgr = RCC_CFGR;
        cfgr &= ~((0xFu << 18) | (1u << 16) | (7u << 8));
        cfgr |= (7u << 18) | (1u << 16) | (4u << 8);
        RCC_CFGR = cfgr;
        RCC_CR |= (1u << 24);
        n = 0;
        while (!(RCC_CR & (1u << 25))) { if (++n > 2000000u) break; }
        RCC_CFGR = (RCC_CFGR & ~3u) | 2u;
        n = 0;
        while (((RCC_CFGR >> 2) & 3u) != 2u) { if (++n > 2000000u) break; }
    }
    RCC_APB2ENR |= (1u << 2) | (1u << 12);
}

static void systick_init(void)
{
    STK_LOAD = 72000u - 1u;
    STK_VAL  = 0;
    STK_CTRL = 7u;
}

static void gpio_init(void)
{
    GPIOA_CRL = (4u << 0) | (3u << 4) | (3u << 8) | (8u << 12)
              | (3u << 16) | (0xBu << 20) | (8u << 24) | (0xBu << 28);
    GPIOA_ODR |= (1u << 3);
    CS_H(); DC_DAT(); RST_H();
}

static void spi_init(void)
{
    SPI1_CR1 = (1u << 2) | ((uint32_t)SPI_BR << 3) | (1u << 6) | (1u << 8) | (1u << 9);
}

static void spi_tx(const uint8_t *p, uint32_t n)
{
    while (n--) {
        while (!(SPI1_SR & 0x02u)) { }
        SPI1_DR8 = *p++;
        while (!(SPI1_SR & 0x01u)) { }
        (void)SPI1_DR8;
    }
}

static void epd_cmd(uint8_t c) { DC_CMD(); CS_L(); spi_tx(&c, 1); CS_H(); }
static void epd_dat(uint8_t d) { DC_DAT(); CS_L(); spi_tx(&d, 1); CS_H(); }

/* BUSY 高=空闲 */
static uint32_t wait_idle(uint32_t to_ms)
{
    uint32_t t0 = g_ticks;
    while (!BUSY()) {
        if ((g_ticks - t0) > to_ms) return 1;
    }
    return 0;
}

static uint8_t rowbuf[EPD_STRIDE];

/* 大黑块 + 外框, 一眼能看出刷没刷 */
static void gen_black(int y)
{
    for (int i = 0; i < EPD_STRIDE; i++) rowbuf[i] = 0;
    for (int x = 0; x < EPD_W; x++) {
        int on = 0;
        if (y < 4 || y >= EPD_H - 4) on = 1;                  /* 上下粗框 */
        if (x < 4 || x >= EPD_W - 4) on = 1;                  /* 左右粗框 */
        if (y >= 40 && y < 120 && x >= 10 && x < 60) on = 1;   /* 大黑块 */
        if (y >= 130 && y < 140) on = 1;                      /* 横向黑条 */
        if (y >= 150 && y < 240 && (x / 6) % 2) on = 1;        /* 竖条纹 */
        if (on) rowbuf[x >> 3] |= (uint8_t)(0x80u >> (x & 7));
    }
}

static void gen_red(int y)
{
    for (int i = 0; i < EPD_STRIDE; i++) rowbuf[i] = 0;
    if (y >= 40 && y < 120) {
        for (int x = 70; x < EPD_W - 10; x++)
            rowbuf[x >> 3] |= (uint8_t)(0x80u >> (x & 7));
    }
}

static void send_plane(uint8_t cmd, void (*gen)(int))
{
    uint8_t tmp[EPD_STRIDE];
    epd_cmd(cmd); DC_DAT(); CS_L();
    for (int y = 0; y < EPD_H; y++) {
        gen(y);
        for (int i = 0; i < EPD_STRIDE; i++) tmp[i] = (uint8_t)~rowbuf[i];
        spi_tx(tmp, EPD_STRIDE);
    }
    CS_H();
}

int main(void)
{
    clock_72mhz();
    systick_init();
    delay_ms(50);
    gpio_init();
    spi_init();

    g_stage = 1;
    /* 硬复位 */
    RST_H(); delay_ms(20);
    RST_L(); delay_ms(5);
    RST_H();

    uint32_t t0 = g_ticks;
    if (wait_idle(5000)) { g_stage = 98; for (;;) { } }
    g_t_ready = g_ticks - t0;
    delay_ms(20);

    g_stage = 2;
    /* UC8151 初始化（微雪 2.13B V4 原序） */
    epd_cmd(0x12); delay_ms(20);
    if (wait_idle(3000)) { g_stage = 97; for (;;) { } }

    epd_cmd(0x01); epd_dat(0xF9); epd_dat(0x00); epd_dat(0x00);
    epd_cmd(0x11); epd_dat(0x03);
    epd_cmd(0x44); epd_dat(0x00); epd_dat(EPD_STRIDE - 1);
    epd_cmd(0x45); epd_dat(0x00); epd_dat(0x00);
                   epd_dat((EPD_H - 1) & 0xFF); epd_dat(((EPD_H - 1) >> 8) & 0xFF);
    epd_cmd(0x4E); epd_dat(0x00);
    epd_cmd(0x4F); epd_dat(0x00); epd_dat(0x00);
    epd_cmd(0x3C); epd_dat(0x05);
    epd_cmd(0x18); epd_dat(0x80);
    epd_cmd(0x21); epd_dat(0x80); epd_dat(0x80);
    if (wait_idle(3000)) { g_stage = 96; for (;;) { } }

    g_stage = 3;
    send_plane(0x24, gen_black);
    send_plane(0x26, gen_red);
    if (wait_idle(3000)) { g_stage = 95; for (;;) { } }

    g_stage = 4;
    epd_cmd(0x20);                      /* 触发刷新 */

    /* 采 30 秒, 20ms 一点 */
    t0 = g_ticks;
    for (int i = 0; i < 1500; i++) {
        uint32_t b = BUSY();
        g_trace[i] = (uint8_t)b;
        if (!b) {
            g_nlow++;
            if (g_t_low == 0xFFFFu) g_t_low = g_ticks - t0;
            g_t_high = 0xFFFFu;         /* 还在忙, 结束时间待定 */
        } else if (g_t_low != 0xFFFFu && g_t_high == 0xFFFFu && g_nlow > 3) {
            g_t_high = g_ticks - t0;    /* 忙完了 */
        }
        delay_ms(20);
    }

    g_stage = 90;
    for (;;) { }
}
