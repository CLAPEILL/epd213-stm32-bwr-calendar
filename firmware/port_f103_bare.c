/*
 * port_f103_bare.c -- STM32F103 端口层（直接写寄存器，不依赖 HAL/CubeMX）
 *
 * 引脚: PA1=RST  PA2=DC  PA3=BUSY  PA4=CS1  PA5=SCK  PA7=SDA(MOSI)
 * SPI1 主机 / 8bit / MSB先出 / 模式0 / 4.5MHz
 *
 * 用 CubeMX 的话别用这个文件，用 port_hal.c。
 */
#include <stdint.h>
#include "epd213b.h"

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

#define SPI_DIV       3        /* 3 -> /16 -> 4.5MHz */

static volatile uint32_t s_ticks;
volatile uint32_t g_stage;     /* 诊断用，OpenOCD 可读 */
volatile uint32_t g_err;

void SysTick_Handler(void) { s_ticks++; }
void HardFault_Handler(void) { g_stage = 0xDEAD; for (;;) { } }

void epd_port_delay_ms(uint32_t ms)
{
    uint32_t t = s_ticks;
    while ((s_ticks - t) < ms) { }
}

uint32_t epd_port_tick_ms(void) { return s_ticks; }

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

void epd_port_init(void)
{
    clock_72mhz();

    STK_LOAD = 72000u - 1u;      /* 1ms */
    STK_VAL  = 0;
    STK_CTRL = 7u;

    /* PA0 下拉输入, PA1/2/4 推挽输出, PA3 上拉输入, PA5/PA7 复用推挽, PA6 输入 */
    GPIOA_CRL = (4u << 0) | (3u << 4) | (3u << 8) | (8u << 12)
              | (3u << 16) | (0xBu << 20) | (8u << 24) | (0xBu << 28);
    GPIOA_ODR |= (1u << 3);

    /* SPI1: MSTR | BR<<3 | SPE | SSM | SSI, 模式0, 8bit */
    SPI1_CR1 = (1u << 2) | ((uint32_t)SPI_DIV << 3) | (1u << 6) | (1u << 8) | (1u << 9);
}

void epd_port_cs(int level)
{
    if (level) GPIOA_BSRR = (1u << 4);
    else       GPIOA_BRR  = (1u << 4);
}

void epd_port_dc(int level)
{
    if (level) GPIOA_BSRR = (1u << 2);
    else       GPIOA_BRR  = (1u << 2);
}

void epd_port_rst(int level)
{
    if (level) GPIOA_BSRR = (1u << 1);
    else       GPIOA_BRR  = (1u << 1);
}

int epd_port_busy_raw(void)
{
    return (int)((GPIOA_IDR >> 3) & 1u);
}

void epd_port_spi_write(const uint8_t *buf, uint32_t len)
{
    while (len--) {
        while (!(SPI1_SR & 0x02u)) { }     /* TXE */
        SPI1_DR8 = *buf++;
        while (!(SPI1_SR & 0x01u)) { }     /* RXNE */
        (void)SPI1_DR8;
    }
}
