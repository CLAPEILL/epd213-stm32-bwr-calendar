/*
 * epd_font.h -- 6x8 点阵文字（ASCII 0x20-0x7F）
 *
 * 依附 epd213b.h 的 epd_buf 工作，也提供回调版本，方便画到别的坐标系统里
 * （例如旋转 90 度排版时）。
 *
 * 字形 6 列宽、8 行高，字距 7px，行高建议 10px（scale=1）。
 * 支持整数放大：scale=2 就是 12x16 的大字。
 */
#ifndef EPD_FONT_H_INCLUDED
#define EPD_FONT_H_INCLUDED

#include <stdint.h>

#define EPD_FONT_ADV    8     /* 字距：字形实占 7 列，留 1px 间隙 */
#define EPD_FONT_H      8     /* 行高（像素） */

/* 逐像素回调，供旋转/裁剪等自定义输出使用 */
typedef void (*epd_plot_fn)(int x, int y, void *ctx);

/* 渲染一个字符，每个着色像素回调一次（已按 scale 展开） */
void epd_glyph(char ch, int x, int y, int scale, epd_plot_fn fn, void *ctx);

/* 字符串宽度（像素），scale>=1 */
int  epd_text_width(const char *s, int scale);

/* 直接画进 epd_buf */
void epd_text       (int x,  int y, const char *s, int scale);
void epd_text_right (int xr, int y, const char *s, int scale);  /* xr = 右边界+1 */
void epd_text_center(int x0, int x1, int y, const char *s, int scale);

#endif /* EPD_FONT_H_INCLUDED */
