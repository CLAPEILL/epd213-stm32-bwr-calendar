/*
 * epd_fontset.h -- 多字号点阵字体集（中文 / 大数字 共用一套接口）
 *
 * 一块 212x104 的小屏想做出版式层级，光靠一种字号是不够的：
 *   - 日期要 60px 才够当主角
 *   - 星期 / 农历 17~20px
 *   - 年月 / 地点 17px
 * 所以字库做成"字体集"：每套自带字高、基线、字距和位图表，
 * 排版代码只认 epd_fontset_t *，换字号就是换个指针。
 *
 * 位图布局：每个字形 h 行，每行 (w+7)/8 字节，bit0 = 最左像素。
 * 同一套字库的所有字形位图首尾相接存在 bits[] 里，字形用 off 定位。
 */
#ifndef EPD_FONTSET_H
#define EPD_FONTSET_H

#include <stdint.h>
#include "epd_font.h"          /* epd_plot_fn */

typedef struct {
    uint16_t cp;               /* unicode 码位，表内按此升序 */
    uint8_t  w;                /* 字宽（像素） */
    uint16_t off;              /* bits[] 内的起始字节 */
} epd_glyph_t;

typedef struct {
    uint8_t  h;                /* 字高（行数） */
    uint8_t  base;             /* 基线在第几行（自上往下） */
    uint8_t  gap;              /* 字间距 */
    uint16_t count;
    const epd_glyph_t *tab;
    const uint8_t     *bits;
} epd_fontset_t;

/* UTF-8 解码：取一个码位，*s 前进；到串尾返回 0 */
uint32_t epd_utf8_next(const char **s);

/* 单个字符步进（含间隙） */
int epd_fs_adv(const epd_fontset_t *fs, uint32_t cp, int scale);

/* 整串宽度（不含尾部间隙） */
int epd_fs_width(const epd_fontset_t *fs, const char *s, int scale);

/* 以基线 (x, ybase) 为原点画一串，返回右端之后的 x（已含间隙） */
int epd_fs_text(const epd_fontset_t *fs, int x, int ybase, const char *s,
                int scale, epd_plot_fn fn, void *ctx);

#endif /* EPD_FONTSET_H */
