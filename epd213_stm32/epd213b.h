/*
 * epd213b.h -- 2.13 寸 104x212 黑白红三色墨水屏驱动（IL0373 兼容）
 *
 * 实测于: SE2213JS0C2 / SPP0451（价签拆机屏）+ 通用驱动板 V1.4 + STM32F103
 *
 * 这个库不含任何 MCU 相关代码，底层由 port 层提供（见文件末尾说明）。
 *
 * ★ 三个必须知道的坑（都实测过）
 *   1) BUSY 是「低=忙, 高=空闲」，和多数屏相反。见 EPD_BUSY_IDLE_HIGH。
 *   2) 0x12 是 DISPLAY REFRESH，不是软复位。初始化里千万别发。
 *   3) 分辨率是 104x212，不是 122x250。按 16 字节/行送会整幅撕裂。
 */
#ifndef EPD213B_H
#define EPD213B_H

#include <stdint.h>

/* ======================= 面板参数 ======================= */
#define EPD_W           104
#define EPD_H           212
#define EPD_STRIDE      ((EPD_W + 7) / 8)      /* 13 字节/行 */
#define EPD_PLANE_SIZE  (EPD_STRIDE * EPD_H)   /* 2756 字节/平面 */

/* ======================= 时序参数 ======================= */
/* BUSY 极性: 本屏 1(高=空闲)。换成常规屏(高=忙)就改 0 */
#define EPD_BUSY_IDLE_HIGH   1

/* 0x11 data entry mode: 0x03=XY 同增  0x01=X增Y减  0x02=X减Y增  0x00=同减
 * 图像上下颠倒时改这里 */
#define EPD_DATA_ENTRY       0x03

#define EPD_REFRESH_TO_MS    40000u   /* 三色整屏刷新 ~24s，留足余量 */

/* ======================= 端口层（需外部实现） =======================
 * 见 port_hal.c（CubeMX/HAL 版）或 port_f103_bare.c（直接寄存器版）
 */
void     epd_port_init(void);                       /* 引脚 + SPI 初始化 */
void     epd_port_cs  (int level);                  /* 1=高 0=低 */
void     epd_port_dc  (int level);                  /* 1=数据 0=命令 */
void     epd_port_rst (int level);                  /* 1=高 0=低 */
int      epd_port_busy_raw(void);                   /* BUSY 原始电平 0/1 */
void     epd_port_spi_write(const uint8_t *buf, uint32_t len);
void     epd_port_delay_ms(uint32_t ms);
uint32_t epd_port_tick_ms(void);                    /* 单调递增毫秒 */

/* ======================= 驱动 API ======================= */
/*
 * 典型流程（每次整屏更新）:
 *
 *   if (epd_init()) { 出错; }        // 复位 + 上电 + 配置寄存器，结束后屏仍上电
 *
 *   epd_buf_clear(); 画黑白内容;  epd_send_plane(EPD_PLANE_BW);
 *   epd_buf_clear(); 画红色内容;  epd_send_plane(EPD_PLANE_RED);
 *   epd_refresh();                   // 阻塞约 24 秒
 *   epd_power_off();                 // 断电，图像保持
 *
 * 第二次更新前若已 power_off，先 epd_power_on()。
 */
#define EPD_PLANE_BW    0
#define EPD_PLANE_RED   1

uint32_t epd_init(void);        /* 0=成功, 其余=失败阶段 */
void     epd_power_on(void);    /* 0x04 */
void     epd_power_off(void);   /* 0x02 */
void     epd_sleep(void);       /* 0x07 深度睡眠, 唤醒要重新 epd_init */
uint32_t epd_refresh(void);     /* 0x12 + 等忙, 0=成功 1=超时 */

/* 单平面缓冲: 1 = 该平面着色（BW 平面=黑, RED 平面=红），发送时自动取反 */
extern uint8_t epd_buf[EPD_PLANE_SIZE];

void epd_send_plane(int plane);
void epd_buf_clear(void);

/* ======================= 开窗（局部）刷新 =======================
 * IL0373 的窗口刷新：只驱动窗口内的行/列，窗口外保持原样（双稳态）。
 * 顺序必须是: epd_partial_in() -> epd_window_set() -> 送数据 ->
 *             epd_refresh() -> epd_partial_out()
 *
 * 注意: 窗口坐标是「面板坐标」(0..103, 0..211)，不是横版卡片坐标；
 *       x 会向下/向上对齐到字节边界(8 像素)。
 *       这是三色屏唯一有可能变快的路子，能否生效取决于屏的 OTP 波形，
 *       所以要用 epd_refresh() 的返回值/耗时自行判断。
 */
/* 底层直通（给 epd213b_mono.c 用，一般不直接调用） */
void     epd_cmd_raw(uint8_t c);
void     epd_dat_raw(const uint8_t *p, uint32_t n);
void     epd_hw_reset_raw(void);
uint32_t epd_wait_idle_raw(uint32_t to_ms);

/* ======================= 单色（黑白）快速模式 =======================
 * 三色屏的 OTP 波形注定 24 秒；把 GxEPD2_213_flex（同尺寸 104x212 IL0373
 * 黑白屏）的波形表写进寄存器，用单色差分刷新可以做到 2 秒 / 局部 0.3 秒。
 * 代价：红色通道不再被驱动，画面上不能再有红色内容。
 * epd_mono_init() 之后用 epd_send_mono(plane) 送图，epd_refresh() 触发。
 */
uint32_t epd_mono_init(int partial);          /* 0=全刷波形 1=局刷波形 */
void     epd_send_mono(int plane);            /* 0=0x10(上一帧) 1=0x13(当前帧) */
uint32_t epd_mono_refresh_win(int x0, int y0, int x1, int y1); /* 0=不局部 */

void epd_window_set(int x0, int y0, int x1, int y1);
void epd_partial_in(void);                                  /* 0x91 */
void epd_partial_out(void);                                 /* 0x92 */
void epd_send_plane_win(int plane, int x0, int y0, int x1, int y1);

/* 绘图原语，都画在 epd_buf 里，越界自动裁掉 */
void epd_pixel    (int x, int y);
void epd_pixel_clr(int x, int y);   /* 清 0，反白字用 */
void epd_hline    (int x0, int x1, int y);
void epd_vline    (int x, int y0, int y1);
void epd_rect     (int x0, int y0, int x1, int y1);
void epd_fill_rect(int x0, int y0, int x1, int y1);
/* 单色位图: 每行 w 像素、按字节补零、MSB 在左，bit=1 着色 */
void epd_bitmap   (int x, int y, int w, int h, const uint8_t *bmp);

#endif /* EPD213B_H */
