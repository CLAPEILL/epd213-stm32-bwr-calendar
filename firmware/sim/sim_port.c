/*
 * sim_port.c -- 宿主机上的假端口层，只为把绘图代码跑在 PC 上出预览图
 * （不参与固件编译）
 */
#include <stdint.h>
#include "epd213b.h"

static uint32_t s_ms;

void epd_port_init(void) { }
void epd_port_cs(int level)   { (void)level; }
void epd_port_dc(int level)   { (void)level; }
void epd_port_rst(int level)  { (void)level; }
int  epd_port_busy_raw(void)  { return 1; }        /* 高=空闲 (本屏极性) */
void epd_port_spi_write(const uint8_t *buf, uint32_t len) { (void)buf; (void)len; }
void epd_port_delay_ms(uint32_t ms) { s_ms += ms; }
uint32_t epd_port_tick_ms(void)     { return s_ms; }
