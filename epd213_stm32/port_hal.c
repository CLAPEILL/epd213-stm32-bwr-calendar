/*
 * port_hal.c -- STM32 HAL / CubeMX 端口层
 *
 * CubeMX 里需要这样配（以 STM32F103C8/C6 为例）:
 *
 *   SPI1 : Mode=Full-Duplex Master (或 Transmit Only Master)
 *          Data Size=8 Bits   First Bit=MSB First
 *          Clock Polarity=Low Clock Phase=1 Edge
 *          NSS=Software       Baud Rate Prescaler = 16 (72MHz/16 = 4.5MHz)
 *
 *   GPIO : PA1  RST   Output Push-Pull, 初始 High
 *          PA2  DC    Output Push-Pull, 初始 High
 *          PA3  BUSY  Input, 上拉
 *          PA4  CS    Output Push-Pull, 初始 High
 *          ★ PA4 千万不要配成 SPI1_NSS 复用，要当普通 GPIO 输出
 *          PA6  MISO 不用，可以留空
 *
 * 注意 RAM: 本库要 epd_buf = 2756 字节。
 *   F103C6 只有 10KB SRAM，够用；F103C8 有 20KB。
 */
#include "main.h"
#include "epd213b.h"

extern SPI_HandleTypeDef hspi1;

#define EPD_CS_PORT    GPIOA
#define EPD_CS_PIN     GPIO_PIN_4
#define EPD_DC_PORT    GPIOA
#define EPD_DC_PIN     GPIO_PIN_2
#define EPD_RST_PORT   GPIOA
#define EPD_RST_PIN    GPIO_PIN_1
#define EPD_BUSY_PORT  GPIOA
#define EPD_BUSY_PIN   GPIO_PIN_3

void epd_port_init(void)
{
    HAL_GPIO_WritePin(EPD_CS_PORT,  EPD_CS_PIN,  GPIO_PIN_SET);
    HAL_GPIO_WritePin(EPD_DC_PORT,  EPD_DC_PIN,  GPIO_PIN_SET);
    HAL_GPIO_WritePin(EPD_RST_PORT, EPD_RST_PIN, GPIO_PIN_SET);
}

void epd_port_cs(int level)
{
    HAL_GPIO_WritePin(EPD_CS_PORT, EPD_CS_PIN, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void epd_port_dc(int level)
{
    HAL_GPIO_WritePin(EPD_DC_PORT, EPD_DC_PIN, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

void epd_port_rst(int level)
{
    HAL_GPIO_WritePin(EPD_RST_PORT, EPD_RST_PIN, level ? GPIO_PIN_SET : GPIO_PIN_RESET);
}

int epd_port_busy_raw(void)
{
    return (HAL_GPIO_ReadPin(EPD_BUSY_PORT, EPD_BUSY_PIN) == GPIO_PIN_SET) ? 1 : 0;
}

void epd_port_spi_write(const uint8_t *buf, uint32_t len)
{
    HAL_SPI_Transmit(&hspi1, (uint8_t *)buf, (uint16_t)len, 1000);
}

void epd_port_delay_ms(uint32_t ms)
{
    HAL_Delay(ms);
}

uint32_t epd_port_tick_ms(void)
{
    return HAL_GetTick();
}
