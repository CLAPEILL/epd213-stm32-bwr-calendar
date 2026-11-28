/*
 * epd_font.c -- 6x8 点阵文字实现
 */
#include "epd_font.h"
#include "epd213b.h"
#include "epd_font6x8.h"

void epd_glyph(char ch, int x, int y, int scale, epd_plot_fn fn, void *ctx)
{
    const uint8_t *g;
    int r, c, dx, dy;

    if (scale < 1) scale = 1;
    g = epd_font6x8[(uint8_t)ch & 0x7F];

    for (r = 0; r < 8; r++) {
        uint8_t bits = g[r];
        if (!bits) continue;
        for (c = 0; c < 8; c++) {
            if (!(bits & (1u << c))) continue;
            for (dy = 0; dy < scale; dy++) {
                for (dx = 0; dx < scale; dx++) {
                    fn(x + c * scale + dx, y + r * scale + dy, ctx);
                }
            }
        }
    }
}

int epd_text_width(const char *s, int scale)
{
    int n = 0;
    if (!s || !*s) return 0;
    if (scale < 1) scale = 1;
    while (s[n]) n++;
    return (n * EPD_FONT_ADV - 1) * scale;   /* 去掉最后一格的字距 */
}

/* epd_buf 直画 */
static void plot_buf(int x, int y, void *ctx)
{
    (void)ctx;
    epd_pixel(x, y);
}

void epd_text(int x, int y, const char *s, int scale)
{
    if (scale < 1) scale = 1;
    while (s && *s) {
        epd_glyph(*s++, x, y, scale, plot_buf, 0);
        x += EPD_FONT_ADV * scale;
    }
}

void epd_text_right(int xr, int y, const char *s, int scale)
{
    epd_text(xr - epd_text_width(s, scale), y, s, scale);
}

void epd_text_center(int x0, int x1, int y, const char *s, int scale)
{
    int w = epd_text_width(s, scale);
    epd_text(x0 + ((x1 - x0) - w) / 2, y, s, scale);
}
