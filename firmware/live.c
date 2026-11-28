/*
 * live.c -- 日历版：屏显示上位机（PC）推过来的日期信息
 *
 * 工作方式:
 *   PC 端 tools/push_info.py 通过 ST-Link 把 live_info_t 写进 g_live，
 *   并更新 ver；本固件每 200ms 轮询一次，ver 变了就整屏重画（约 24 秒）。
 *
 *   写入期间目标被 OpenOCD halt 住，所以结构体不会读到一半 —— 不需要锁。
 *
 *   日历一天只变一次，所以平时屏是断电静息的，不耗电也不闪。
 *
 * 编译: startup_stm32f103xb.s + epd213b.c + epd_font.c + epd_fontset.c
 *       + epd_card_cal.c + port_f103_bare.c + live.c
 */
#include "epd213b.h"
#include "epd_card_cal.h"
#include "epd_live.h"

extern volatile uint32_t g_stage, g_err;
volatile uint32_t g_ref_ms;      /* 最近一次整屏刷新耗时 */
volatile uint32_t g_draws;       /* 一共画过几次，PC 端用它确认数据被吃下去了 */
volatile uint32_t g_polls;       /* 轮询次数，用来确认主循环还活着 */
volatile uint32_t g_last_ver;    /* 最后一次看到/处理的 ver */

/* PC 端写这块内存；开机时是 0（.bss），所以第一次开机走默认值兜底 */
live_info_t g_live;

/* 编译期默认值，RAM 里的 g_live 不可信（比如没真正复位的软启动）时用它兜底 */
static const live_info_t k_default = {
    LIVE_MAGIC, 0,
    "2026", "十一月",
    "28", "星期六", "农历十月二十", "北京",
    LIVE_F_WEEKEND
};

static void load_default(live_info_t *dst)
{
    const uint32_t *s = (const uint32_t *)&k_default;
    uint32_t *d = (uint32_t *)dst;
    uint32_t i;
    for (i = 0; i < sizeof(live_info_t) / 4; i++) d[i] = s[i];
}

/* 用 volatile 读做一次快照，避免编译器把 g_live 读进寄存器后不再刷新 */
static void snap(live_info_t *dst)
{
    volatile uint32_t *src = (volatile uint32_t *)&g_live;
    uint32_t *d = (uint32_t *)dst;
    uint32_t i;
    for (i = 0; i < sizeof(live_info_t) / 4; i++) d[i] = src[i];
}

/* 按结构体内容整屏重画 */
static void render(const live_info_t *d)
{
    epd_cal_info_t c;
    uint32_t t0;

    c.year    = d->year;
    c.month   = d->month;
    c.day     = d->day;
    c.wday    = d->wday;
    c.lunar   = d->lunar;
    c.loc     = d->loc;
    c.weekend = (d->flags & LIVE_F_WEEKEND) ? 1 : 0;

    /* 每次都完整初始化：重置 + 上电 + 重新配置，避免多次刷新后状态残留 */
    if (epd_init()) { g_err = 3; return; }

    epd_buf_clear();
    epd_card_cal(EPD_CARD_BLACK, &c);
    epd_send_plane(EPD_PLANE_BW);

    epd_buf_clear();
    epd_card_cal(EPD_CARD_RED, &c);
    epd_send_plane(EPD_PLANE_RED);

    t0 = epd_port_tick_ms();
    if (epd_refresh()) { g_err = 4; epd_power_off(); return; }
    g_ref_ms = epd_port_tick_ms() - t0;

    epd_power_off();
}

int main(void)
{
    live_info_t cur, again;
    uint32_t seen;

    g_stage = 1;
    if (epd_init()) { g_err = 1; g_stage = 99; for (;;) { } }

    /* 开机先画一次当前内容；RAM 里的数据不合法就用默认值 */
    snap(&cur);
    if (cur.magic != LIVE_MAGIC) load_default(&cur);
    seen = cur.ver;
    g_stage = 20;
    render(&cur);
    g_draws = 1;
    g_stage = 90;

    for (;;) {
        snap(&cur);
        g_polls++;
        g_last_ver = cur.ver;

        if (cur.magic != LIVE_MAGIC || cur.ver == seen) {
            epd_port_delay_ms(200);
            continue;
        }

        /* 两次快照一致才动手，防止正好撞上 PC 在写 */
        epd_port_delay_ms(80);
        snap(&again);
        if (again.ver != cur.ver) continue;

        seen = again.ver;
        g_stage = 20;
        render(&again);
        g_draws++;
        g_stage = 90;
    }
}
