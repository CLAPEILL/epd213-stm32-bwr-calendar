/*
 * sim_main.c -- 在 PC 上把日历卡片渲染成图片
 *
 * 两种用法:
 *   1) 版式预览（用内置 demo 数据）:
 *        sim.exe <scale> [out.ppm] [--quiet]
 *   2) 喂真实数据渲染（上位机用）:
 *        sim.exe <scale> <datafile> <out.ppm> [--quiet]
 *      datafile 是纯文本，7 行，每行一个字段（顺序见下），空行表示空串。
 *      这个顺序必须和 server.py / push_info.py 的 FIELDS 一致。
 *
 * 产物是 PPM（黑/白/红三色），再由上位机转成 PNG 显示。
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "epd213b.h"
#include "epd_card_cal.h"

extern uint8_t epd_buf[EPD_PLANE_SIZE];
extern const epd_cal_info_t epd_cal_demo;

static uint8_t bw[EPD_PLANE_SIZE];
static uint8_t rd[EPD_PLANE_SIZE];

/* 数据文件的 7 行字段，和 push_info.FIELDS / epd_cal_info_t 一一对应 */
enum {
    F_YEAR, F_MONTH, F_DAY, F_WDAY, F_LUNAR, F_LOC, F_WEEKEND,
    F_COUNT
};
#define FLEN 48
static char g_f[F_COUNT][FLEN];

static int getbit(const uint8_t *b, int x, int y)
{
    return (b[(unsigned)y * EPD_STRIDE + (x >> 3)] >> (7 - (x & 7))) & 1;
}

/* 读 7 行数据；行尾的 \r\n 都去掉，超长截断 */
static int load_fields(const char *path)
{
    FILE *f;
    int i;
    for (i = 0; i < F_COUNT; i++) g_f[i][0] = 0;

    f = fopen(path, "rb");
    if (!f) {
        fprintf(stderr, "cannot open %s\n", path);
        return 0;
    }
    for (i = 0; i < F_COUNT; i++) {
        int n = 0, c;
        while ((c = fgetc(f)) != EOF && c != '\n') {
            if (c == '\r') continue;
            if (n < FLEN - 1) g_f[i][n++] = (char)c;
        }
        g_f[i][n] = 0;
        if (c == EOF) break;
    }
    fclose(f);
    return 1;
}

static void info_from_fields(epd_cal_info_t *o)
{
    o->year    = g_f[F_YEAR];
    o->month   = g_f[F_MONTH];
    o->day     = g_f[F_DAY];
    o->wday    = g_f[F_WDAY];
    o->lunar   = g_f[F_LUNAR];
    o->loc     = g_f[F_LOC];
    o->weekend = atoi(g_f[F_WEEKEND]) ? 1 : 0;
}

int main(int argc, char **argv)
{
    int scale = (argc > 1) ? atoi(argv[1]) : 4;
    const char *datafile = NULL;
    const char *outfile = "card.ppm";
    int quiet = 0;
    const epd_cal_info_t *info = &epd_cal_demo;
    epd_cal_info_t from_file;
    int i, x, y;
    FILE *f;

    if (scale < 1) scale = 1;

    /* 参数里挑 --quiet，剩下的按位置解释 */
    {
        const char *pos[4];
        int np = 0;
        for (i = 1; i < argc; i++) {
            if (!strcmp(argv[i], "--quiet")) { quiet = 1; continue; }
            if (np < 4) pos[np++] = argv[i];
        }
        /* pos[0]=scale 已在上面取过；给两个参数才是 datafile+out.ppm，
           只给一个参数时它是输出文件名（用内置 demo 数据） */
        if (np >= 3) { datafile = pos[1]; outfile = pos[2]; }
        else if (np == 2) outfile = pos[1];
    }

    if (datafile && load_fields(datafile)) {
        info_from_fields(&from_file);
        info = &from_file;
    }

    /* 黑层 */
    epd_buf_clear();
    epd_card_cal(EPD_CARD_BLACK, info);
    memcpy(bw, epd_buf, EPD_PLANE_SIZE);

    /* 红层 */
    epd_buf_clear();
    epd_card_cal(EPD_CARD_RED, info);
    memcpy(rd, epd_buf, EPD_PLANE_SIZE);

    /* ASCII 预览（一个面板像素一个字符，方便判断越界/重叠） */
    if (!quiet) {
        for (y = 0; y < EPD_H; y++) {
            char line[EPD_W + 1];
            for (x = 0; x < EPD_W; x++) {
                if (getbit(bw, x, y))      line[x] = '#';
                else if (getbit(rd, x, y)) line[x] = 'R';
                else                       line[x] = '.';
            }
            line[EPD_W] = 0;
            printf("%s\n", line);
        }
    }

    /* PPM 输出 */
    f = fopen(outfile, "wb");
    if (!f) {
        fprintf(stderr, "cannot write %s\n", outfile);
        return 1;
    }
    fprintf(f, "P6\n%d %d\n255\n", EPD_W * scale, EPD_H * scale);
    for (y = 0; y < EPD_H * scale; y++) {
        for (x = 0; x < EPD_W * scale; x++) {
            int px = x / scale, py = y / scale;
            unsigned char c[3];
            if (getbit(bw, px, py))      { c[0] = 26;  c[1] = 26;  c[2] = 30;  }
            else if (getbit(rd, px, py)) { c[0] = 186; c[1] = 44;  c[2] = 44;  }
            else                         { c[0] = 246; c[1] = 246; c[2] = 240; }
            fwrite(c, 1, 3, f);
        }
    }
    fclose(f);
    if (!quiet) printf("\nwrote %s %dx%d\n", outfile, EPD_W * scale, EPD_H * scale);
    return 0;
}
