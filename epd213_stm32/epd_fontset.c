/*
 * epd_fontset.c -- 字体集渲染：UTF-8 解码 + 二分查字 + 位图展开
 *
 * 画到哪里由回调决定，所以卡片排版可以先把坐标系旋转 90 度再画，
 * 同一份代码画黑层和红层互不干扰。
 */
#include "epd_fontset.h"

/* 空格的字库里没有墨迹，按字高的 1/3 给个步进 */
#define SPACE_DIV   3

uint32_t epd_utf8_next(const char **sp)
{
    const unsigned char *s = (const unsigned char *)*sp;
    uint32_t cp;
    int n, i;

    if (!s || !*s) return 0;
    if (*s < 0x80) { *sp += 1; return *s; }
    if ((*s & 0xE0) == 0xC0)      { cp = *s & 0x1F; n = 2; }
    else if ((*s & 0xF0) == 0xE0) { cp = *s & 0x0F; n = 3; }
    else if ((*s & 0xF8) == 0xF0) { cp = *s & 0x07; n = 4; }
    else { *sp += 1; return 0xFFFD; }

    for (i = 1; i < n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *sp += 1; return 0xFFFD; }
        cp = (cp << 6) | (s[i] & 0x3F);
    }
    *sp += n;
    return cp;
}

static const epd_glyph_t *fs_find(const epd_fontset_t *fs, uint32_t cp)
{
    int lo = 0, hi = (int)fs->count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint16_t v = fs->tab[mid].cp;
        if (v == cp) return &fs->tab[mid];
        if (v < cp) lo = mid + 1;
        else        hi = mid - 1;
    }
    return 0;
}

static int space_adv(const epd_fontset_t *fs, int scale)
{
    return (fs->h / SPACE_DIV + 1) * scale;
}

int epd_fs_adv(const epd_fontset_t *fs, uint32_t cp, int scale)
{
    const epd_glyph_t *g;

    if (scale < 1) scale = 1;
    if (cp == ' ') return space_adv(fs, scale);
    g = fs_find(fs, cp);
    return g ? (g->w + fs->gap) * scale : 0;
}

int epd_fs_width(const epd_fontset_t *fs, const char *s, int scale)
{
    int w = 0;
    uint32_t cp;

    if (!s || !*s) return 0;
    if (scale < 1) scale = 1;
    while ((cp = epd_utf8_next(&s)) != 0)
        w += epd_fs_adv(fs, cp, scale);
    /* 最后一个字后面不留间隙 */
    return w > 0 ? w - fs->gap * scale : 0;
}

int epd_fs_text(const epd_fontset_t *fs, int x, int ybase, const char *s,
                int scale, epd_plot_fn fn, void *ctx)
{
    uint32_t cp;

    if (!s) return x;
    if (scale < 1) scale = 1;

    while ((cp = epd_utf8_next(&s)) != 0) {
        const epd_glyph_t *g;
        int stride, r, c, dx, dy, ytop;

        if (cp == ' ') { x += space_adv(fs, scale); continue; }
        g = fs_find(fs, cp);
        if (!g || !g->w) continue;

        stride = (g->w + 7) >> 3;
        ytop = ybase - fs->base;

        for (r = 0; r < (int)fs->h; r++) {
            const uint8_t *row = fs->bits + g->off + r * stride;
            for (c = 0; c < (int)g->w; c++) {
                if (!(row[c >> 3] & (1u << (c & 7)))) continue;
                for (dy = 0; dy < scale; dy++)
                    for (dx = 0; dx < scale; dx++)
                        fn(x + c * scale + dx, ytop + r * scale + dy, ctx);
            }
        }
        x += (g->w + fs->gap) * scale;
    }
    return x;
}
