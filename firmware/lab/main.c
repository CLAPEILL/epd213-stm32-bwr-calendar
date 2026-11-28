/*
 * main.c -- STM32F103C6/C8 + 2.13" 122x250 黑白红三色墨水屏
 *           裸机驱动 + 自检图案（无 HAL / 无库）
 *
 * 硬件:
 *   屏     : SE2213JS0C2 / SPP0451  (122x250, 24pin FPC, 三色)
 *   驱动板 : 墨水屏驱动板 V1.4 (24/26/34P 通用, 板载 68uH 升压)
 *   MCU    : STM32F103C6 (32KB Flash / 10KB RAM)
 *
 * 接线:
 *   PA1 = RST      PA2 = DC       PA3 = BUSY
 *   PA4 = CS1      PA5 = SCK      PA7 = SDA(MOSI)
 *   3V3 -> 3.3V    GND -> GND     CS2 悬空
 *
 * ★ 关于 BUSY 极性（踩过的坑）:
 *   这块屏的 BUSY 是「低电平=忙, 高电平=空闲」，和常见的「高=忙」相反。
 *   官方 2.13B V3 驱动的写法是 busy = !BUSY; while(busy)，即等 BUSY 变高。
 *   如果按「高=忙」去等，会表现得像屏完全不响应：
 *     复位后 BUSY 为高 -> 被判成永久忙 -> 初始化超时
 *     刷新命令发出后 BUSY 变低 15~20 秒 -> 被判成"立刻空闲" -> 以为没反应
 *   改 BUSY_IDLE_HIGH 为 0 即可切回常规极性。
 */
#include <stdint.h>

/* ======================= 配置 ======================= */
#define BUSY_IDLE_HIGH  1        /* 1= BUSY 高=空闲(本屏)   0= BUSY 低=空闲 */
#define SPI_BR          3        /* 0:/2 1:/4 2:/8(9M) 3:/16(4.5M) 4:/32 */
#define REFRESH_TO_MS   40000u   /* 整屏刷新超时 */

/* ======================= 寄存器 ======================= */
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

/* ======================= 诊断 ======================= */
volatile uint32_t g_stage   = 0;
volatile uint32_t g_ticks   = 0;
volatile uint32_t g_err     = 0;
volatile uint32_t g_init_ms = 0;    /* 初始化耗时 */
volatile uint32_t g_ref_ms  = 0;    /* 整屏刷新耗时 */
volatile uint32_t g_t_start = 0;    /* 发命令后多久开始忙, 0xFFFF=没忙过 */
volatile uint8_t  g_trace[200];     /* 刷新期间 BUSY 采样, 100ms 一点 */

void SysTick_Handler(void) { g_ticks++; }
void HardFault_Handler(void) { g_stage = 0xDEAD; for (;;) { } }

static void delay_ms(uint32_t ms)
{
    uint32_t t = g_ticks;
    while ((g_ticks - t) < ms) { }
}

/* ======================= 引脚 ======================= */
#define CS_L()   (GPIOA_BRR  = (1u << 4))
#define CS_H()   (GPIOA_BSRR = (1u << 4))
#define DC_CMD() (GPIOA_BRR  = (1u << 2))
#define DC_DAT() (GPIOA_BSRR = (1u << 2))
#define RST_L()  (GPIOA_BRR  = (1u << 1))
#define RST_H()  (GPIOA_BSRR = (1u << 1))
#define BUSY_RAW ((GPIOA_IDR >> 3) & 1u)
#if BUSY_IDLE_HIGH
  #define BUSY_IDLE()  (BUSY_RAW)
#else
  #define BUSY_IDLE()  (!BUSY_RAW)
#endif

/* ======================= 时钟 / 外设 ======================= */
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

/* ======================= 屏 ======================= */
/* 面板分辨率。
 * 这颗 IC 是 IL0373 行为(0x04 上电 / 0x10,0x13 送图 / 0x12 刷新)，
 * 原生分辨率 104x212；先按它跑，整屏对齐就说明是这块。 */
#define EPD_W        104
#define EPD_H        212
#define EPD_STRIDE   ((EPD_W + 7) / 8)          /* 16 字节/行 */

static void epd_cmd(uint8_t c) { DC_CMD(); CS_L(); spi_tx(&c, 1); CS_H(); }
static void epd_dat(uint8_t d) { DC_DAT(); CS_L(); spi_tx(&d, 1); CS_H(); }

/* 等屏空闲; 返回 0=成功 1=超时 */
static uint32_t epd_wait(uint32_t to_ms)
{
    uint32_t t0 = g_ticks;
    while (!BUSY_IDLE()) {
        if ((g_ticks - t0) > to_ms) return 1;
    }
    return 0;
}

static void epd_reset(void)
{
    RST_H(); delay_ms(20);
    RST_L(); delay_ms(10);
    RST_H(); delay_ms(100);          /* 等内部 LDO 稳 */
}

static void epd_set_window(void)
{
    epd_cmd(0x44); epd_dat(0x00); epd_dat(EPD_STRIDE - 1);      /* X: 0..15 */
    epd_cmd(0x45); epd_dat(0x00); epd_dat(0x00);                /* Y: 0..249 */
                   epd_dat((EPD_H - 1) & 0xFF); epd_dat(((EPD_H - 1) >> 8) & 0xFF);
    epd_cmd(0x4E); epd_dat(0x00);
    epd_cmd(0x4F); epd_dat(0x00); epd_dat(0x00);
}

/*
 * 初始化（SSD1680 三色寄存器集）
 * 注意: 这块屏 0x12 = DISPLAY REFRESH, 不是软复位, 千万别在初始化里发!
 *       上电用 0x04 (Power ON)。
 */
static uint32_t epd_init(void)
{
    uint32_t t0 = g_ticks;

    g_stage = 4;
    epd_reset();
    g_stage = 5;
    if (epd_wait(5000)) { g_err = 1; return 1; }   /* 复位后应很快空闲 */

    g_stage = 6;
    epd_cmd(0x04);                                 /* Power ON: 打开升压 */
    if (epd_wait(5000)) { g_err = 2; return 1; }

    g_stage = 7;
    epd_cmd(0x00); epd_dat(0x0F); epd_dat(0x89);   /* LUT 取 OTP, 使能升压 */
    epd_cmd(0x61); epd_dat(EPD_W); epd_dat(0x00);
                   epd_dat(EPD_H & 0xFF); epd_dat(EPD_H >> 8);
    epd_cmd(0x50); epd_dat(0x77);                  /* VCOM / 数据间隔 */
    epd_cmd(0x11); epd_dat(0x03);                  /* X 增 Y 增 */
    /* 不设 0x44/0x45 窗口: 官方 V3 驱动也不设, 靠地址计数器自动回卷。
       设错单位(像素 vs 字节)会把整幅图打成竖条。 */
    g_stage = 8;
    if (epd_wait(5000)) { g_err = 3; return 1; }

    g_init_ms = g_ticks - t0;
    return 0;
}

/* -------- 图案: 1 = 该平面着色(BW 平面=黑, RED 平面=红), 0 = 不着色 -------- */
static uint8_t rowbuf[EPD_STRIDE];

static void make_black(int y)
{
    int i;
    for (i = 0; i < EPD_STRIDE; i++) rowbuf[i] = 0;
    for (int x = 0; x < EPD_W; x++) {
        int on = 0;
        if (y < 3 || y >= EPD_H - 3) on = 1;                        /* 上下边框 */
        if (x < 3 || x >= EPD_W - 3) on = 1;                        /* 左右边框 */
        if (y >= 22 && y < EPD_H / 2 - 12 && x >= 6 && x < EPD_W / 2 - 4) on = 1;  /* 左上黑块 */
        if (y >= EPD_H / 2 - 4 && y < EPD_H / 2 + 4) on = 1;        /* 中间横线 */
        if (y >= EPD_H / 2 + 12 && y < EPD_H - 12) {                /* 下方竖条纹 */
            if (((x / 6) & 1) == 0) on = 1;
        }
        if (on) rowbuf[x >> 3] |= (uint8_t)(0x80u >> (x & 7));
    }
}

static void make_red(int y)
{
    for (int i = 0; i < EPD_STRIDE; i++) rowbuf[i] = 0;
    if (y >= 22 && y < EPD_H / 2 - 12) {                            /* 右上红块 */
        for (int x = EPD_W / 2 + 4; x < EPD_W - 6; x++)
            rowbuf[x >> 3] |= (uint8_t)(0x80u >> (x & 7));
    }
}

/* 边生成边发：BW/RED 平面各 4000 字节，RAM 只占 16 字节 */
static void epd_send_plane(uint8_t cmd, void (*gen)(int))
{
    uint8_t tmp[EPD_STRIDE];
    epd_cmd(cmd); DC_DAT(); CS_L();
    for (int y = 0; y < EPD_H; y++) {
        gen(y);
        /* 屏内 RAM: 0 = 着色, 1 = 白色/透明，所以取反 */
        for (int i = 0; i < EPD_STRIDE; i++) tmp[i] = (uint8_t)~rowbuf[i];
        spi_tx(tmp, EPD_STRIDE);
    }
    CS_H();
}

/* 触发刷新并等完成; 同时记录"多久开始忙"和"总共刷多久" */
static uint32_t epd_refresh(void)
{
    uint32_t t0, t_start = 0xFFFFu;

    g_stage = 20;
    epd_cmd(0x12);                     /* DISPLAY REFRESH 整屏刷新 */
    t0 = g_ticks;

    for (;;) {
        uint32_t el   = g_ticks - t0;
        uint32_t idle = BUSY_IDLE();

        if (!idle && t_start == 0xFFFFu) t_start = el;
        if (idle && t_start != 0xFFFFu && el > t_start + 30u) break;
        if (el > REFRESH_TO_MS) {
            g_t_start = t_start;
            g_ref_ms  = el;
            g_err     = 4;
            return 1;
        }
        /* 顺便每 100ms 记一个采样点 */
        if (t_start != 0xFFFFu && (el / 100u) < 200u)
            g_trace[el / 100u] = (uint8_t)(idle ? 1 : 0);
        delay_ms(2);
    }

    g_t_start = t_start;
    g_ref_ms  = g_ticks - t0;
    g_stage   = 21;
    return 0;
}

static void epd_sleep(void)
{
    epd_cmd(0x02);                     /* Power OFF */
}

int main(void)
{
    clock_72mhz();
    systick_init();
    delay_ms(50);
    gpio_init();
    spi_init();

    g_stage = 1;
    if (epd_init()) { g_stage = 99; for (;;) { } }

    g_stage = 10;
    epd_send_plane(0x10, make_black);   /* 黑白平面 DTM1 */
    epd_send_plane(0x13, make_red);     /* 红色平面 DTM2 */

    if (epd_refresh()) { g_stage = 98; for (;;) { } }

    epd_sleep();
    g_stage = 90;
    for (;;) { }
}
