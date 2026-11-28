/*
 * probe.c -- 一次性跑多组初始化序列，判断屏到底有没有响应
 *
 * 判据: 任何一次真正的刷新, BUSY 一定被拉高 15~20 秒。
 *       所以只看 "发完命令后 2 秒内 BUSY 有没有升起来"。
 *
 * 每组测试前都做一次硬复位, 组间互不影响。
 * 结果写进 g_r_b0 / g_r_max / g_r_t 三个数组, 用 OpenOCD 读出来。
 *
 * 接线: PA1=RST PA2=DC PA3=BUSY PA4=CS1 PA5=SCK PA7=SDA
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

/* ---------------- 结果区 ---------------- */
#define NTEST 12
volatile uint32_t g_stage  = 0;
volatile uint32_t g_ticks  = 0;
volatile uint32_t g_r_b0[NTEST];    /* 测试开始前 BUSY */
volatile uint32_t g_r_max[NTEST];   /* 观察窗内是否出现高电平 1/0 */
volatile uint32_t g_r_t[NTEST];     /* 首次升高用时 ms, 0xFFFF=没升 */
volatile uint32_t g_r_end[NTEST];   /* 观察窗结束时 BUSY */

void SysTick_Handler(void) { g_ticks++; }
void HardFault_Handler(void) { g_stage = 0xDEAD; for (;;) { } }

static void delay_ms(uint32_t ms)
{
    uint32_t t = g_ticks;
    while ((g_ticks - t) < ms) { }
}

/* ---------------- 引脚 ---------------- */
#define CS_L()   (GPIOA_BRR  = (1u << 4))
#define CS_H()   (GPIOA_BSRR = (1u << 4))
#define BUSY()   ((GPIOA_IDR >> 3) & 1u)

static uint8_t g_inv = 0;          /* 1 = DC 极性反转 */

#define DC_CMD() do { if (g_inv) GPIOA_BSRR = (1u << 2); \
                      else       GPIOA_BRR  = (1u << 2); } while (0)
#define DC_DAT() do { if (g_inv) GPIOA_BRR  = (1u << 2); \
                      else       GPIOA_BSRR = (1u << 2); } while (0)
#define RST_L()  (GPIOA_BRR  = (1u << 1))
#define RST_H()  (GPIOA_BSRR = (1u << 1))

/* ---------------- 底层 ---------------- */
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
    /* PA0 下拉输入, PA1/PA2/PA4 推挽输出, PA3 上拉输入, PA5/PA7 复用推挽 */
    GPIOA_CRL = (4u << 0) | (3u << 4) | (3u << 8) | (8u << 12)
              | (3u << 16) | (0xBu << 20) | (8u << 24) | (0xBu << 28);
    GPIOA_ODR |= (1u << 3);        /* BUSY 用上拉, 悬空也能读到确定值 */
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

static void epd_reset(void)
{
    RST_H(); delay_ms(20);
    RST_L(); delay_ms(5);
    RST_H(); delay_ms(20);
    delay_ms(50);
}

static void win(void)
{
    epd_cmd(0x44); epd_dat(0x00); epd_dat(EPD_STRIDE - 1);
    epd_cmd(0x45); epd_dat(0x00); epd_dat(0x00);
                   epd_dat((EPD_H - 1) & 0xFF); epd_dat(((EPD_H - 1) >> 8) & 0xFF);
    epd_cmd(0x4E); epd_dat(0x00);
    epd_cmd(0x4F); epd_dat(0x00); epd_dat(0x00);
}

/* 整平面填同一个字节 */
static void fill(uint8_t cmd, uint8_t v)
{
    uint8_t b[EPD_STRIDE];
    for (int i = 0; i < EPD_STRIDE; i++) b[i] = v;
    epd_cmd(cmd); DC_DAT(); CS_L();
    for (int y = 0; y < EPD_H; y++) spi_tx(b, EPD_STRIDE);
    CS_H();
}

/* ---------------- 各组实验 ---------------- */

static void t_none(void) { }

static void t_swr(void) { epd_cmd(0x12); }          /* 软复位 */
static void t_pwr(void) { epd_cmd(0x04); }          /* Power ON */
static void t_pon_off(void) { epd_cmd(0x04); delay_ms(200); epd_cmd(0x02); }

/* UC8151D 时序（微雪 2.13B V4 原序，122x250 三色） */
static void t_v4(void)
{
    epd_cmd(0x12); delay_ms(20);
    epd_cmd(0x01); epd_dat(0xF9); epd_dat(0x00); epd_dat(0x00);
    epd_cmd(0x11); epd_dat(0x03);
    win();
    epd_cmd(0x3C); epd_dat(0x05);
    epd_cmd(0x18); epd_dat(0x80);
    epd_cmd(0x21); epd_dat(0x80); epd_dat(0x80);
    fill(0x24, 0xFF);
    fill(0x26, 0xFF);
    epd_cmd(0x20);                                   /* Master Activation */
}

/* SS1680 时序（微雪 2.13B V3 风格 + 122x250 分辨率）*/
static void t_v3(void)
{
    epd_cmd(0x04); delay_ms(20);
    epd_cmd(0x00); epd_dat(0x0F); epd_dat(0x89);
    epd_cmd(0x61); epd_dat(0x7A); epd_dat(0x00); epd_dat(0xFA); epd_dat(0x00);
    epd_cmd(0x50); epd_dat(0x77);
    epd_cmd(0x11); epd_dat(0x03);
    win();
    fill(0x10, 0xFF);
    fill(0x13, 0xFF);
    epd_cmd(0x12);                                   /* Display Refresh */
}

/* SSD1680 + 0x21/0x22 更新控制，走 0x20 主激活 */
static void t_v3b(void)
{
    epd_cmd(0x04); delay_ms(20);
    epd_cmd(0x00); epd_dat(0x0F); epd_dat(0x89);
    epd_cmd(0x61); epd_dat(0x7A); epd_dat(0x00); epd_dat(0xFA); epd_dat(0x00);
    epd_cmd(0x11); epd_dat(0x03);
    win();
    fill(0x10, 0xFF);
    fill(0x13, 0xFF);
    epd_cmd(0x21); epd_dat(0x00); epd_dat(0x80);
    epd_cmd(0x22); epd_dat(0xF7);
    epd_cmd(0x20);
}

/* 只发驱动输出控制 + 分辨率，看有没有任何反馈 */
static void t_reg(void)
{
    epd_cmd(0x00); epd_dat(0x0F); epd_dat(0x89);
    epd_cmd(0x61); epd_dat(0x7A); epd_dat(0x00); epd_dat(0xFA); epd_dat(0x00);
}

static void (*const g_fn[NTEST])(void) = {
    t_none, t_none,
    t_swr,  t_swr,
    t_pwr,  t_pwr,
    t_reg,  t_reg,
    t_v4,   t_v4,
    t_v3,   t_v3b,
};

static const uint8_t g_invtab[NTEST] = {
    0, 1,  0, 1,  0, 1,  0, 1,  0, 1,  0, 0,
};

static void run_one(int i)
{
    g_inv = g_invtab[i];
    epd_reset();
    g_r_b0[i] = BUSY();

    g_fn[i]();

    uint32_t t0 = g_ticks, first = 0xFFFFu, saw = 0;
    while ((g_ticks - t0) < 2000u) {
        if (BUSY()) {
            if (!saw) { saw = 1; first = g_ticks - t0; }
        }
        delay_ms(2);
    }
    g_r_max[i] = saw;
    g_r_t[i]   = first;
    g_r_end[i] = BUSY();
}

int main(void)
{
    clock_72mhz();
    systick_init();
    delay_ms(50);
    gpio_init();
    spi_init();
    g_stage = 1;

    for (int i = 0; i < NTEST; i++) {
        g_stage = 10 + i;
        run_one(i);
    }

    g_stage = 90;
    for (;;) { }
}
