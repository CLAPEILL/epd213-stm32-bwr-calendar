#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
server.py -- 墨水屏日历上位机（本地网页）

跑起来后打开 http://127.0.0.1:8765 ，能看到:
  - 今天的日期 / 星期 / 农历 / 干支 / 位置
  - 墨水屏即将显示的画面（1:1 渲染，用的是屏上同一份排版代码）
  - 一键把今天的日历推到屏上
  - 每天定时自动刷新（默认 00:05），关机错过也会在启动后补推
  - 画屏次数、刷新耗时等硬件状态

数据通路和 push_info.py 完全一样：本机日期 -> 农历换算 -> 结构体 -> SWD 写进 STM32 RAM。
"""
import argparse
import datetime
import json
import os
import struct
import subprocess
import sys
import threading
import time
import webbrowser
import zlib
from collections import deque
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from urllib.parse import urlparse, parse_qs

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.dirname(HERE)
ROOT = os.path.dirname(TOOLS)
sys.path.insert(0, TOOLS)

import push_info as P          # 复用打包 / 推送 / 农历换算，避免两份实现走偏
import geoloc as G             # 自动读位置（IP 定位）

# 临时文件必须放在 ASCII 路径下：MinGW 编译的 sim.exe 用 fopen 读不了中文路径
WORK = r"C:/devtools/epd_upper"
SIM = r"C:\devtools\epdsim\sim\sim.exe"
REBUILD = os.path.join(ROOT, "firmware", "sim", "build_sim.sh")
STATE_FILE = os.path.join(HERE, "state.json")

REFRESH_WAIT = 27              # 推送后等屏刷完再回读状态
TICK = 20                      # 调度线程检查间隔（秒）

# ------------------------------------------------------------------ 状态
LOCK = threading.Lock()
STATE = {
    "date": "",
    "fields": {},
    "flags": 0,
    "ver": 0,
    "png": None,
    "push": {"busy": False, "last": 0, "draws": None, "stage": None,
             "ref_ms": None, "result": "", "date": ""},
    "settings": {"location": "", "loc_auto": True, "daily": False, "at": "00:05"},
    "loc": {},                     # 自动定位结果（见 geoloc.current）
    "next_run": 0,
    "log": deque(maxlen=60),
}


def log(msg, level="info"):
    with LOCK:
        STATE["log"].append({"t": time.time(), "level": level, "msg": msg})
    try:
        print("[%s] %s" % (level, msg))
    except Exception:
        pass


def load_state():
    try:
        with open(STATE_FILE, "r", encoding="utf-8") as f:
            return json.load(f)
    except Exception:
        return {}


def save_state(d):
    try:
        with open(STATE_FILE, "w", encoding="utf-8") as f:
            json.dump(d, f, ensure_ascii=False, indent=2)
    except Exception as e:
        log("保存状态失败: %s" % e, "warn")


# ------------------------------------------------------------------ 预览渲染
def ppm_to_png(ppm):
    """P6 PPM -> PNG（手写编码，不依赖 Pillow）"""
    pos = 0
    n = len(ppm)

    def token():
        nonlocal pos
        while pos < n and ppm[pos:pos + 1].isspace():
            pos += 1
        start = pos
        while pos < n and not ppm[pos:pos + 1].isspace():
            pos += 1
        return ppm[start:pos]

    if token() != b"P6":
        return None
    w = int(token())
    h = int(token())
    int(token())                       # maxval
    pos += 1                           # 头后面那个单字节空白
    data = ppm[pos:pos + w * h * 3]
    if len(data) < w * h * 3:
        return None

    raw = bytearray()
    stride = w * 3
    for y in range(h):                 # 每行前面加 filter type 0
        raw.append(0)
        raw += data[y * stride:(y + 1) * stride]

    def chunk(tag, body):
        c = tag + body
        return struct.pack(">I", len(body)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    ihdr = struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", ihdr)
            + chunk(b"IDAT", zlib.compress(bytes(raw), 6))
            + chunk(b"IEND", b""))


def ensure_renderer():
    if os.path.exists(SIM):
        return True
    log("预览渲染器不存在，尝试重新编译…", "warn")
    try:
        subprocess.run(["sh", REBUILD, "1"], capture_output=True, timeout=120)
    except Exception as e:
        log("编译渲染器失败: %s" % e, "error")
    return os.path.exists(SIM)


def render_preview(fields, flags):
    """把字段喂给 sim.exe 渲染成 PNG，失败返回 None"""
    if not ensure_renderer():
        return None
    os.makedirs(WORK, exist_ok=True)
    data_path = os.path.join(WORK, "card_data.txt")
    ppm_path = os.path.join(WORK, "card.ppm")
    try:
        with open(data_path, "w", encoding="utf-8", newline="\n") as f:
            for key, _ in P.FIELDS:
                f.write((fields.get(key) or "").replace("\n", " ") + "\n")
            f.write(("1" if flags else "0") + "\n")
        r = subprocess.run([SIM, "2", data_path, ppm_path, "--quiet"],
                           capture_output=True, timeout=15)
        if r.returncode != 0:
            log("渲染失败: %s" % r.stderr.decode("utf-8", "replace")[:120], "warn")
            return None
        with open(ppm_path, "rb") as f:
            return ppm_to_png(f.read())
    except Exception as e:
        log("渲染异常: %s" % e, "warn")
        return None


def loc_for_display(cfg=None):
    """屏上顶栏显示哪个位置：自动模式用定位结果，否则用手填的"""
    cfg = cfg or P.load_config()
    if cfg.get("loc_auto", True):
        with LOCK:
            g = dict(STATE["loc"])
        if g.get("city"):
            return g["city"], g.get("prov", "")
    return cfg.get("location", ""), cfg.get("loc_prov", "")


def do_locate(force=False, timeout=4, render=True):
    """读取当前位置并重算预览（force=True 忽略 6 小时缓存）"""
    g = G.current(force=force, timeout=timeout)
    with LOCK:
        STATE["loc"] = g
    if g.get("ok"):
        log("位置：%s（%s%s，IP %s）"
            % (g.get("city"), g.get("source"), "，缓存" if g.get("cached") else "",
               g.get("ip") or "-"), "ok")
        # 落一份到 config.json：命令行推送 / 别处读配置也能拿到同一个城市
        cfg = P.load_config()
        if cfg.get("loc_auto", True):
            cfg["location"] = g.get("city", "")
            cfg["loc_prov"] = g.get("prov", "")
            P.save_config(cfg)
    else:
        log("定位失败，沿用「%s」：%s" % (g.get("city") or "默认", (g.get("err") or "")[:70]), "warn")
    if render:
        refresh_today()
    return g


def refresh_today(reason=""):
    """重算今天的字段并重渲染预览"""
    cfg = P.load_config()
    today = datetime.date.today()
    city, prov = loc_for_display(cfg)
    fields, flags = P.compose(today, city, prov)
    png = render_preview(fields, flags)
    with LOCK:
        STATE["date"] = today.isoformat()
        STATE["fields"] = fields
        STATE["flags"] = flags
        STATE["png"] = png
        STATE["settings"] = {"location": cfg.get("location", ""),
                             "loc_auto": bool(cfg.get("loc_auto", True)),
                             "daily": bool(cfg.get("daily")),
                             "at": cfg.get("at", "00:05")}
        STATE["ver"] += 1
    return fields, flags


def set_settings(location=None, loc_auto=None, daily=None, at=None):
    cfg = P.load_config()
    if location is not None:
        cfg["location"] = (location or "").strip()[:6]
        # 手填了名字就不再自动覆盖；清空则回到自动
        cfg["loc_auto"] = not cfg["location"]
        if not cfg["loc_auto"]:
            cfg["loc_prov"] = ""      # 手填时别拿旧省名去兜底，可能张冠李戴
    if loc_auto is not None:
        cfg["loc_auto"] = bool(loc_auto)
    if daily is not None:
        cfg["daily"] = bool(daily)
    if at is not None:
        cfg["at"] = at
    P.save_config(cfg)
    with LOCK:
        STATE["settings"] = {"location": cfg.get("location", ""),
                             "loc_auto": bool(cfg.get("loc_auto", True)),
                             "daily": bool(cfg.get("daily")),
                             "at": cfg.get("at", "00:05")}
    if cfg.get("loc_auto", True) and not (STATE["loc"] or {}).get("city"):
        do_locate(force=True)      # 刚回到自动模式但还没定位结果，立刻读一次
    else:
        refresh_today()
    return cfg


# ------------------------------------------------------------------ 推送
def do_push(reason=""):
    with LOCK:
        if STATE["push"]["busy"]:
            return False, "正在推送中，等这次刷完"
        fields = dict(STATE["fields"])
        flags = STATE["flags"]
        day = STATE["date"]
        if not fields:
            return False, "还没算出今天的数据"
        STATE["push"]["busy"] = True
        STATE["push"]["result"] = "正在写入…"

    def work():
        ok, msg = False, ""
        try:
            payload = P.pack(fields, int(time.time()), flags)
            addr = P.push(payload)
            with LOCK:
                STATE["push"]["last"] = time.time()
                STATE["push"]["date"] = day
                STATE["push"]["result"] = "已写入 0x%08X，屏刷新中" % addr
            log("已写入 0x%08X（%s）" % (addr, reason or "手动"), "ok")

            time.sleep(REFRESH_WAIT)
            draws = P.read_words("g_draws", 1)
            stage = P.read_words("g_stage", 1)
            ref = P.read_words("g_ref_ms", 1)
            with LOCK:
                STATE["push"]["draws"] = draws[0] if draws else None
                STATE["push"]["stage"] = stage[0] if stage else None
                STATE["push"]["ref_ms"] = ref[0] if ref else None
                STATE["push"]["result"] = "刷新完成，用时 %.1f s" % ((ref[0] if ref else 0) / 1000.0)
            ok = True
            msg = "刷新完成 %s ms" % (ref[0] if ref else "?")
            log("屏刷新完成：画屏 %s 次，耗时 %s ms"
                % (draws[0] if draws else "?", ref[0] if ref else "?"), "ok")

            st = load_state()
            st["pushed_date"] = day
            st["pushed_at"] = time.time()
            save_state(st)
        except SystemExit as e:
            msg = str(e).strip()[:160]
            log("推送失败: %s" % msg, "error")
        except Exception as e:
            msg = str(e)[:160]
            log("推送异常: %s" % msg, "error")
        finally:
            with LOCK:
                STATE["push"]["busy"] = False
                if not ok:
                    STATE["push"]["result"] = "失败：" + (msg or "未知错误")

    threading.Thread(target=work, daemon=True).start()
    return True, "已开始推送"


def _next_run(at):
    try:
        hh, mm = [int(x) for x in at.split(":")]
    except Exception:
        hh, mm = 0, 5
    now = datetime.datetime.now()
    t = now.replace(hour=hh, minute=mm, second=0, microsecond=0)
    if t <= now:
        t += datetime.timedelta(days=1)
    return t


# ------------------------------------------------------------------ 调度
def scheduler():
    """每天定时推一次；关机错过了就在启动后补推"""
    while True:
        try:
            cfg = P.load_config()
            at = cfg.get("at", "00:05")
            daily = bool(cfg.get("daily"))
            with LOCK:
                busy = STATE["push"]["busy"]
                nxt = _next_run(at) if daily else None
                STATE["next_run"] = nxt.timestamp() if nxt else 0
                stale = STATE["date"] != datetime.date.today().isoformat()

            # 跨过零点就先把预览换成新的一天（界面不会停在昨天）
            if stale:
                refresh_today()
                log("日期变了，预览已切到 %s" % datetime.date.today().isoformat())

            if daily and not busy:
                st = load_state()
                today = datetime.date.today().isoformat()
                try:
                    hh, mm = [int(x) for x in at.split(":")]
                except Exception:
                    hh, mm = 0, 5
                due = datetime.datetime.now().replace(hour=hh, minute=mm, second=0, microsecond=0)
                if st.get("pushed_date") != today and datetime.datetime.now() >= due:
                    # 每天重新确认一次位置（笔记本换了网络/换了地方也能跟上）
                    if P.load_config().get("loc_auto", True):
                        do_locate(force=True)      # 里面会 refresh_today
                    else:
                        refresh_today()
                    log("到点了，开始推送今天（%s）的日历" % today)
                    do_push("每日自动")
        except Exception as e:
            log("调度异常: %s" % e, "warn")
        time.sleep(TICK)


# ------------------------------------------------------------------ HTTP
class Handler(BaseHTTPRequestHandler):
    server_version = "EPDCalendar/1.0"

    def log_message(self, fmt, *args):
        pass                          # 静音访问日志，别把控制台刷满

    def _send(self, code, body, ctype="application/json; charset=utf-8"):
        if isinstance(body, str):
            body = body.encode("utf-8")
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.send_header("Cache-Control", "no-store")
        self.end_headers()
        try:
            self.wfile.write(body)
        except (BrokenPipeError, ConnectionResetError):
            pass

    def _json(self, obj, code=200):
        self._send(code, json.dumps(obj, ensure_ascii=False))

    def do_GET(self):
        u = urlparse(self.path)
        path, qs = u.path, parse_qs(u.query)
        if path in ("/", "/index.html"):
            try:
                with open(os.path.join(HERE, "ui.html"), "rb") as f:
                    self._send(200, f.read(), "text/html; charset=utf-8")
            except OSError as e:
                self._send(500, "ui.html 读不到: %s" % e, "text/plain; charset=utf-8")
        elif path == "/api/state":
            with LOCK:
                snap = {
                    "ts": time.time(),
                    "date": STATE["date"],
                    "fields": STATE["fields"],
                    "flags": STATE["flags"],
                    "ver": STATE["ver"],
                    "has_preview": STATE["png"] is not None,
                    "push": dict(STATE["push"]),
                    "settings": dict(STATE["settings"]),
                    "loc": dict(STATE["loc"]),
                    "next_run": STATE["next_run"],
                    "log": list(STATE["log"])[-30:],
                }
            self._json(snap)
        elif path == "/preview.png":
            with LOCK:
                png = STATE["png"]
                ver = STATE["ver"]
            if png:
                self._send(200, png, "image/png")
            else:
                self._send(404, b"no preview", "text/plain")
        elif path == "/api/preview":
            # 预览任意一天（不写屏）：/api/preview?date=2027-02-06
            d = (qs.get("date") or [""])[0]
            try:
                day = datetime.date.fromisoformat(d) if d else datetime.date.today()
            except ValueError:
                day = datetime.date.today()
            cfg = P.load_config()
            city, prov = loc_for_display(cfg)
            fields, flags = P.compose(day, city, prov)
            png = render_preview(fields, flags)
            self._json({"date": day.isoformat(), "fields": fields, "flags": flags,
                        "png": bool(png)})
            with LOCK:
                STATE["png"] = png
                STATE["ver"] += 1
        else:
            self._send(404, "not found", "text/plain; charset=utf-8")

    def do_POST(self):
        path = urlparse(self.path).path
        n = int(self.headers.get("Content-Length") or 0)
        body = {}
        if n:
            try:
                body = json.loads(self.rfile.read(n).decode("utf-8"))
            except Exception:
                body = {}

        if path == "/api/push":
            ok, msg = do_push(reason=body.get("reason", "手动"))
            self._json({"ok": ok, "msg": msg})
        elif path == "/api/settings":
            cfg = set_settings(location=body.get("location"),
                               loc_auto=body.get("loc_auto"),
                               daily=body.get("daily"),
                               at=body.get("at"))
            log("设置已更新：位置=%s（%s），每日自动=%s（%s）"
                % (cfg.get("location") or "自动", "自动定位" if cfg.get("loc_auto") else "手填",
                   "开" if cfg.get("daily") else "关", cfg.get("at")))
            self._json({"ok": True, "settings": cfg})
        elif path == "/api/locate":
            force = body.get("force", True)
            g = do_locate(force=bool(force))
            self._json({"ok": bool(g.get("ok")), "loc": g,
                        "msg": ("已定位到 %s" % g.get("city")) if g.get("ok")
                               else ("定位失败：%s" % (g.get("err") or "")[:80])})
        elif path == "/api/refresh":
            refresh_today()
            self._json({"ok": True})
        else:
            self._send(404, "not found", "text/plain; charset=utf-8")


# ------------------------------------------------------------------ main
if __name__ == "__main__":
    ap = argparse.ArgumentParser(description="墨水屏日历上位机")
    ap.add_argument("--port", type=int, default=8765)
    ap.add_argument("--no-browser", action="store_true")
    args = ap.parse_args()

    cfg = P.load_config()
    with LOCK:
        STATE["settings"] = {"location": cfg.get("location", ""),
                             "loc_auto": bool(cfg.get("loc_auto", True)),
                             "daily": bool(cfg.get("daily")),
                             "at": cfg.get("at", "00:05")}

    log("上位机启动，正在读取位置和今天的日期…")
    if cfg.get("loc_auto", True):
        do_locate(force=False, timeout=3, render=False)   # 缓存 6 小时内是瞬时的
    else:
        log("位置：%s（手填）" % (cfg.get("location") or "未设置"))
    fields, flags = refresh_today()
    log("今天：%s年%s %s日 %s · %s" % (fields["year"], fields["month"], fields["day"],
                                          fields["wday"], fields["lunar"]), "ok")
    log("每日自动刷新：%s（%s）"
        % ("开" if cfg.get("daily") else "关", cfg.get("at")),
        "ok" if cfg.get("daily") else "warn")
    if fields.get("_loc_note"):
        log(fields["_loc_note"], "warn")

    def read_hw_async():
        """启动时回读一次画屏次数/刷新耗时，界面不用等第一次推送才有数"""
        try:
            draws = P.read_words("g_draws", 1)
            stage = P.read_words("g_stage", 1)
            ref = P.read_words("g_ref_ms", 1)
            with LOCK:
                STATE["push"]["draws"] = draws[0] if draws else None
                STATE["push"]["stage"] = stage[0] if stage else None
                STATE["push"]["ref_ms"] = ref[0] if ref else None
            log("已连上芯片：画屏 %s 次，上次刷新 %s ms"
                % (draws[0] if draws else "?", ref[0] if ref else "?"), "ok")
        except Exception as e:
            log("读芯片状态失败（ST-Link 没插？）：%s" % str(e)[:80], "warn")

    threading.Thread(target=read_hw_async, daemon=True).start()
    threading.Thread(target=scheduler, daemon=True).start()

    # 端口候选：先试指定端口，再试几个常用端口。
    # 不用 port..port+7 连续试探 —— Windows 上常有 Hyper-V 保留的端口段，
    # 连续试探会一路撞到 10013（拒绝访问）然后误报"端口都被占用"。
    cands = []
    for c in [args.port, args.port + 1, 8765, 8766, 8788, 8800, 9000, 9001, 8080]:
        if 1024 < c < 65536 and c not in cands:
            cands.append(c)

    httpd = None
    for cand in cands:
        try:
            httpd = ThreadingHTTPServer(("127.0.0.1", cand), Handler)
            port = cand
            break
        except OSError:
            continue
    if httpd is None:
        raise SystemExit("没有可用端口（试过 %s）" % cands)

    url = "http://127.0.0.1:%d/" % port
    log("界面地址 %s" % url, "ok")
    if not args.no_browser:
        threading.Timer(0.8, lambda: webbrowser.open(url)).start()
    try:
        httpd.serve_forever()
    except KeyboardInterrupt:
        log("已退出")
