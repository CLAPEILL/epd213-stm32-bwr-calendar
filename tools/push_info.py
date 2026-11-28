#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
push_info.py -- 把当天的日期 / 农历 / 星期推到墨水屏上

数据通路:
    本机日期 -> 农历换算 -> 打包成 120 字节结构体（布局见 epd213_stm32/epd_live.h）
    -> 通过 ST-Link 的 SWD，用 OpenOCD 直接写进 STM32 的 RAM
    -> 固件发现版本号变了，就整屏重画（三色整屏约 24 秒）

不用接串口、不用装驱动，ST-Link 兼当数据线。
日历一天只变一次，所以屏幕平时断电静息，不耗电。

用法:
    python tools/push_info.py                   # 推一次（今天就现在）
    python tools/push_info.py --verify          # 推一次，并确认屏真的重画了
    python tools/push_info.py --daily           # 常驻：每天 00:05 推一次
    python tools/push_info.py --dry-run         # 只打印将要显示的内容，不碰硬件
    python tools/push_info.py --date 2027-02-06 # 指定日期（调试用）
    python tools/push_info.py --loc 上海        # 临时换位置，不写入配置
    python tools/push_info.py --locate          # 强制重新识别位置（忽略缓存）

位置默认自动读取（IP 定位，见 tools/geoloc.py），不用手填。
"""
import argparse
import datetime
import json
import os
import re
import struct
import subprocess
import sys
import threading
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ELF = os.path.join(ROOT, "firmware", "fw.elf")
CONFIG = os.path.join(ROOT, "tools", "config.json")
FONT_H = os.path.join(ROOT, "epd213_stm32", "epd_fonts_data.h")

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import lunar as L
import geoloc as G

# 工具链位置：默认按 xPack 的安装路径找，也可以用环境变量覆盖
#   EPD_DEVTOOLS   工具链根目录（默认 C:\devtools）
#   EPD_GCC        arm-none-eabi-gcc 所在 bin 目录
#   EPD_OCD        openocd.exe 路径
DEVTOOLS = os.environ.get("EPD_DEVTOOLS", r"C:\devtools")
OCD_ROOT = os.path.join(DEVTOOLS, "xpack-openocd-0.12.0-6")
GCC_BIN = os.environ.get("EPD_GCC", os.path.join(DEVTOOLS, "xpack-arm-none-eabi-gcc-13.2.1-1.1", "bin"))
OCD = os.environ.get("EPD_OCD", os.path.join(OCD_ROOT, "bin", "openocd.exe"))
OCD_SCRIPTS = os.environ.get("EPD_OCD_SCRIPTS", os.path.join(OCD_ROOT, "openocd", "scripts"))
NM = os.path.join(GCC_BIN, "arm-none-eabi-nm.exe")
GDB = os.path.join(GCC_BIN, "arm-none-eabi-gdb.exe")

LIVE_MAGIC = 0x4550444C
LIVE_F_WEEKEND = 0x01

# 必须和 epd_live.h 里的字段顺序/长度一致
FIELDS = [
    ("year", 8), ("month", 16), ("day", 8),
    ("wday", 20), ("lunar", 32), ("loc", 24),
]

WEEKDAY = ["星期一", "星期二", "星期三", "星期四", "星期五", "星期六", "星期日"]
CN_MONTH = ["", "一月", "二月", "三月", "四月", "五月", "六月",
            "七月", "八月", "九月", "十月", "十一月", "十二月"]


# ---------------------------------------------------------------- 配置
DEFAULT_CONFIG = {"location": "北京", "loc_auto": True, "loc_prov": "",
                  "daily": True, "at": "00:05"}


def load_config():
    try:
        with open(CONFIG, "r", encoding="utf-8") as f:
            cfg = json.load(f)
    except Exception:
        cfg = dict(DEFAULT_CONFIG)
    for k, v in DEFAULT_CONFIG.items():
        cfg.setdefault(k, v)
    return cfg


def save_config(cfg):
    os.makedirs(os.path.dirname(CONFIG), exist_ok=True)
    with open(CONFIG, "w", encoding="utf-8") as f:
        json.dump(cfg, f, ensure_ascii=False, indent=2)


# ---------------------------------------------------------------- 排版
_CS = None


def font_charset():
    """从生成的字库里读出覆盖了哪些字符，用来检查缺字"""
    global _CS
    if _CS is not None:
        return _CS or None
    try:
        with open(FONT_H, "r", encoding="utf-8") as f:
            _CS = {int(cp, 16) for cp in re.findall(r"\{0x([0-9A-Fa-f]{4})\s*,", f.read())}
    except OSError:
        _CS = set()
    return _CS or None


def _covered(s, cs):
    return bool(s) and all(ch == " " or ord(ch) in cs for ch in s)


def fit_loc(city, prov=""):
    """(屏上要显示的位置, 提示语)

    字库是按"省级 + 全部地级市"生成的，但仍可能有县区名、乡镇名没覆盖。
    缺字时固件会画成 ?，所以这里逐级退到省名，保证屏上是干净的字。
    """
    cs = font_charset()
    city = (city or "").strip()[:6]
    prov = (prov or "").strip()[:6]
    if not cs or _covered(city, cs):
        return city, ""
    if _covered(prov, cs):
        return prov, "「%s」有字不在字库里，屏上改显示省名「%s」" % (city, prov)
    return city, "「%s」有字不在字库里，屏上会显示 ?" % city


def compose(day, location, prov=""):
    """datetime.date + 位置 -> 屏上的 6 个字符串 + flags

    长度都是按屏上那一格的实际宽度反推的：
      月份块  20px 中文，最多 3 字（"十一月"/"十二月"）
      农历    17px，右侧栏从 x=92 到 204，最多 6 字
      位置    17px，顶栏右对齐，最多 6 字
    """
    l = L.solar_to_lunar(day)

    lunar = L.format_lunar(l)
    # "农历" 前缀占两格；闰月那种 7 字会顶出右边界，就把前缀让出去
    if len(lunar) <= 4:
        lunar = "农历" + lunar

    loc, note = fit_loc(location, prov)

    f = {
        "year": "%d" % day.year,
        "month": CN_MONTH[day.month],
        "day": "%d" % day.day,
        "wday": WEEKDAY[day.weekday()],
        "lunar": lunar[:6],
        "loc": loc,
        # 下面几项只给上位机界面看，不进结构体
        "gz": "%s%s年" % L.ganzhi_year(l.year),
        "doy": "第 %d 天" % day.timetuple().tm_yday,
        "_loc_note": note,
    }
    flags = LIVE_F_WEEKEND if day.weekday() >= 5 else 0
    return f, flags


def check_glyphs(fields):
    cs = font_charset()
    if not cs:
        return []
    missing = []
    for k, v in fields.items():
        if k.startswith("_"):
            continue
        for ch in v:
            if ch != " " and ord(ch) not in cs and ch not in missing:
                missing.append(ch)
    return missing


# ---------------------------------------------------------------- 打包
def utf8_fit(s, size):
    """按 UTF-8 字符边界截断，保证固件读到的不是半个汉字"""
    b = (s or "").encode("utf-8")
    if len(b) <= size - 1:
        return b
    return b[:size - 1].decode("utf-8", "ignore").encode("utf-8")


def pack(fields, ver, flags=0):
    buf = struct.pack("<II", LIVE_MAGIC, ver)
    for key, size in FIELDS:
        buf += utf8_fit(fields.get(key, ""), size).ljust(size, b"\0")
    buf += struct.pack("<I", flags)
    return buf


# ---------------------------------------------------------------- 写进芯片
def symbol_addr(name):
    if not os.path.exists(ELF):
        raise SystemExit("找不到 %s，先编译固件" % ELF)
    out = subprocess.run([NM, ELF], capture_output=True, text=True).stdout
    for line in out.splitlines():
        p = line.split()
        if len(p) == 3 and p[2] == name:
            return int(p[0], 16)
    raise SystemExit("固件里没有符号 %s —— firmware/live.c 没编译进去？" % name)


import socket
from contextlib import contextmanager


@contextmanager
def gdb_server():
    """临时起一个 OpenOCD，halt 住目标并开 3333 端口给 GDB 用"""
    proc = subprocess.Popen(
        [OCD, "-s", OCD_SCRIPTS,
         "-f", "interface/stlink.cfg", "-f", "target/stm32f1x.cfg",
         "-c", "init; halt"],
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
    )
    try:
        for _ in range(60):
            try:
                socket.create_connection(("127.0.0.1", 3333), 0.2).close()
                break
            except OSError:
                time.sleep(0.2)
        else:
            raise SystemExit("OpenOCD 没起来：ST-Link 插好了吗？")
        yield
    finally:
        proc.terminate()
        try:
            proc.wait(timeout=5)
        except Exception:
            proc.kill()


def gdb(commands):
    """在已有的 OpenOCD 上跑一串 GDB 命令，返回输出"""
    args = [GDB, "-q", "-batch", ELF]
    for c in ["set confirm off", "set pagination off",
              "target extended-remote localhost:3333"] + list(commands):
        args += ["-ex", c]
    r = subprocess.run(args, capture_output=True, text=True, encoding="utf-8", errors="replace")
    return (r.stdout or "") + (r.stderr or "")


# 同一进程里可能有多个线程碰 ST-Link（上位机的"读状态"和"推送"），
# 两个 OpenOCD 会抢 3333 端口，导致 restore 悄悄失败。这里串行化。
_GDB_LOCK = threading.Lock()

_WORD_RE = re.compile(r"0x[0-9a-fA-F]+(?:\s*<[^>]*>)?:\s+((?:0x[0-9a-fA-F]+\s*)+)")


def _hex_words(out):
    vals = []
    for line in out.splitlines():
        m = _WORD_RE.match(line)
        if m:
            vals += [int(x, 16) for x in m.group(1).split()]
    return vals


def push(payload):
    """
    整块结构体写进 RAM，并回读校验。
    写入期间目标被 halt，固件不可能读到半截数据，所以不需要加锁；
    但写之前要确认 ST-Link 真的写进去了 —— 克隆版 ST-Link 偶尔会静默失败。
    """
    tmp = r"C:/devtools/live_info.bin"          # 必须是 ASCII 路径
    os.makedirs(os.path.dirname(tmp), exist_ok=True)
    with open(tmp, "wb") as fp:
        fp.write(payload)

    addr = symbol_addr("g_live")
    magic, ver = struct.unpack_from("<II", payload, 0)

    with _GDB_LOCK:
        for _ in range(3):
            with gdb_server():
                out = gdb(["monitor halt",
                           "restore %s binary 0x%08X" % (tmp, addr),
                           "x/2wx 0x%08X" % addr,
                           "monitor resume",
                           "detach"])
            got = _hex_words(out)
            if len(got) >= 2 and got[0] == magic and got[1] == ver:
                return addr
            time.sleep(0.4)
    raise SystemExit("写入 RAM 失败（回读校验不一致），检查 ST-Link 连接后重试")


def read_words(sym, count=1):
    addr = symbol_addr(sym)
    with _GDB_LOCK:
        with gdb_server():
            out = gdb(["monitor halt",
                       "x/%dwx 0x%08X" % (count, addr),
                       "monitor resume",
                       "detach"])
    # 带调试符号时 gdb 会打印 "0x20000b80 <g_draws>:\t0x00000002"
    return _hex_words(out)


def show(fields, flags=0, day=None):
    """按屏上的版式打印，肉眼就能对上"""
    chip = "[%s]" % fields["month"]
    print("=" * 46)
    print("  %-8s %s%s" % (chip, fields["year"], fields["loc"].rjust(20)))
    print("  " + "-" * 42)
    print("  %-6s %s" % (fields["day"], fields["wday"] + ("   [周末→红色]" if flags else "")))
    print("  %-6s %s" % ("", fields["lunar"]))
    print("=" * 46)


def next_run(now, hour, minute):
    """下一次 hour:minute 的时间点"""
    t = now.replace(hour=hour, minute=minute, second=0, microsecond=0)
    if t <= now:
        t += datetime.timedelta(days=1)
    return t


def resolve_loc(cfg, args, verbose=True):
    """定位优先级：--loc（手填） > 自动读取 > 配置里存的旧值

    返回 (city, prov, 来源说明)
    """
    if args.loc:
        return args.loc.strip()[:6], cfg.get("loc_prov", ""), "手动指定"

    if not cfg.get("loc_auto", True):
        return cfg.get("location", ""), cfg.get("loc_prov", ""), "配置里手填的"

    info = G.current(force=getattr(args, "locate", False))
    if verbose:
        if info.get("ok"):
            print("位置：%s（%s，IP %s%s）"
                  % (info.get("city"), info.get("source"), info.get("ip"),
                     "，缓存" if info.get("cached") else ""))
        else:
            print("位置：自动识别失败（%s），用上次的「%s」"
                  % (info.get("err", "")[:80], info.get("city")))
    return info.get("city", ""), info.get("prov", ""), "自动(%s)" % info.get("source", "?")


def main():
    ap = argparse.ArgumentParser(description="把日期推到墨水屏")
    ap.add_argument("--loc", default=None, help="位置文字，如 北京 / 上海 / 深圳")
    ap.add_argument("--locate", action="store_true", help="强制重新识别位置（忽略缓存）")
    ap.add_argument("--date", default=None, help="指定日期 YYYY-MM-DD（调试用）")
    ap.add_argument("--daily", action="store_true", help="常驻：每天定时推一次")
    ap.add_argument("--at", default="00:05", help="--daily 的推送时刻，默认 00:05")
    ap.add_argument("--verify", action="store_true", help="推送后确认屏已重画")
    ap.add_argument("--dry-run", action="store_true", help="只打印内容，不写硬件")
    args = ap.parse_args()

    cfg = load_config()
    if args.loc:
        cfg["location"] = args.loc

    hh, mm = [int(x) for x in args.at.split(":")]

    if args.daily:
        print("自动模式：每天 %02d:%02d 推一次（Ctrl+C 退出）" % (hh, mm))
        print()
    elif not args.dry_run:
        print("渲染今天的日历并推送到墨水屏（三色整屏约 24 秒）")
        print()

    last = None
    while True:
        day = (datetime.date.fromisoformat(args.date) if args.date
               else datetime.date.today())
        city, prov, src = resolve_loc(cfg, args)
        fields, flags = compose(day, city, prov)
        payload = pack(fields, int(time.time()), flags)
        show(fields, flags, day)
        if fields.get("_loc_note"):
            print("  [位置] " + fields["_loc_note"])

        miss = check_glyphs(fields)
        if miss:
            err = "字库里没有这些字，屏上会显示成 ?：" + "".join(miss)
            print("  [警告] " + err)
            if not args.dry_run:
                print()

        if args.dry_run:
            return

        if payload[8:] != (last or b"")[8:]:      # 忽略版本号那 4 字节
            addr = push(payload)
            print("已写入 0x%08X，屏开始刷新（约 24 秒）" % addr)
            last = payload
            if args.verify:
                print("等待 32 秒后确认…")
                time.sleep(32)
                draws = read_words("g_draws", 1)
                stage = read_words("g_stage", 1)
                ref = read_words("g_ref_ms", 1)
                print("  画屏次数 g_draws = %s" % (draws[0] if draws else "?"))
                print("  当前阶段 g_stage = %s   (90=空闲, 99/98=出错)" % (stage[0] if stage else "?"))
                print("  上次刷新耗时     = %s ms" % (ref[0] if ref else "?"))
        else:
            print("内容和屏上一样，跳过")

        if not args.daily:
            return

        t = next_run(datetime.datetime.now(), hh, mm)
        print("下次推送：%s" % t.strftime("%Y-%m-%d %H:%M"))
        while True:
            left = (t - datetime.datetime.now()).total_seconds()
            if left <= 0:
                break
            time.sleep(min(60, left))


if __name__ == "__main__":
    try:
        main()
    except KeyboardInterrupt:
        print("\n已停止")
