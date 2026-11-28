#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
design_proto.py -- 日历卡版式原型（PIL 直出，模拟墨水屏二值/三色）

画布 = 屏上横版 212x104。所有字形按 1:1 光栅化后阈值化，
和固件点阵字库看到的效果一致。

字号纪律（屏 5.3px/mm，2.13 寸 40mm 宽）：
    中文最小 15px（2.8mm，可读下限）
    大数字 56~66px 必须 1:1 光栅，绝不放大小字模

用法: py -3 tools/design_proto.py [a|b|c|d|all]
"""
import os
import sys
from PIL import Image, ImageDraw, ImageFont

W, H = 212, 104
THR = 110
REG = r"C:\Windows\Fonts\msyh.ttc"
BOLD = r"C:\Windows\Fonts\msyhbd.ttc"
OUT = r"C:\devtools"

INK = (24, 24, 28)
RED = (186, 32, 42)
PAPER = (247, 245, 239)
EDGE_L, EDGE_R = 8, 204

_fc = {}


def F(path, size):
    k = (path, size)
    if k not in _fc:
        _fc[k] = ImageFont.truetype(path, size)
    return _fc[k]


class Canvas:
    def __init__(self):
        self.im = Image.new("RGB", (W, H), PAPER)

    def _mask(self, s, font):
        box = Image.new("L", (W + 120, H + 120), 255)
        ImageDraw.Draw(box).text((60, 80), s, font=font, fill=0, anchor="ls")
        return box.point(lambda v: 255 if v < THR else 0)

    def text(self, x, y, s, font, color=INK, align="l"):
        """y 是基线；align=l/r/m（m 时 x 为中心）"""
        mask = self._mask(s, font)
        bb = mask.getbbox()
        if not bb:
            return 0
        # mask 的原点就贴在 (x+dx, y-80)，文字在 mask 内从 bb[0] 开始
        dx = -bb[0]
        if align == "r":
            dx = -bb[2]
        elif align == "m":
            dx = -(bb[0] + bb[2]) // 2
        self.im.paste(color, (x + dx, y - 80), mask)
        return bb[2] - bb[0]

    def tw(self, s, font):
        mask = self._mask(s, font)
        bb = mask.getbbox()
        return (bb[2] - bb[0]) if bb else 0

    def ink(self, s, font):
        """墨迹 (w, h, top_y_offset_from_baseline)"""
        bb = self._mask(s, font).getbbox()
        return (bb[2] - bb[0], bb[3] - bb[1], bb[1] - 80) if bb else (0, 0, 0)

    def hline(self, x0, x1, y, color=INK, t=1):
        ImageDraw.Draw(self.im).rectangle([x0, y, x1, y + t - 1], fill=color)

    def vline(self, x, y0, y1, color=INK, t=1):
        ImageDraw.Draw(self.im).rectangle([x, y0, x + t - 1, y1], fill=color)

    def rect(self, x0, y0, x1, y1, color=INK):
        ImageDraw.Draw(self.im).rectangle([x0, y0, x1, y1], fill=color)

    def save(self, name, scale=3):
        big = self.im.resize((W * scale, H * scale), Image.NEAREST)
        p = os.path.join(OUT, "proto_%s.png" % name)
        big.save(p)
        return p


# ============================================================ A 信息型
def scheme_a():
    """顶部一行年月 + 干支 + 地点，细线；大数字 + 右侧两行（星期/农历）"""
    c = Canvas()
    f15, f17, f22, fbig = F(REG, 15), F(REG, 17), F(REG, 22), F(BOLD, 64)

    c.text(EDGE_L, 18, "2026年11月", f15)
    c.text(EDGE_L + 108, 18, "丙午", f15)
    c.text(EDGE_R, 18, "北京", f15, align="r")
    c.hline(EDGE_L, EDGE_R, 24, INK, 2)

    c.text(4, 92, "28", fbig)
    c.text(92, 56, "星期六", f22, RED)
    c.text(92, 84, "农历十月二十", f15)
    return c.save("a")


# ============================================================ B 红块型
def scheme_b():
    """左上红色实心块装月份，右侧年份；大数字 + 星期 + 农历挤压在一栏"""
    c = Canvas()
    f15, f20, fbig = F(REG, 15), F(REG, 20), F(BOLD, 60)

    bw = c.tw("十一月", f15) + 14
    c.rect(EDGE_L, 7, EDGE_L + bw - 1, 27, RED)
    c.text(EDGE_L + 7, 23, "十一月", f15, PAPER)
    c.text(EDGE_L + bw + 9, 23, "2026", f15)
    c.text(EDGE_R, 23, "北京", f15, align="r")

    c.hline(EDGE_L, EDGE_R, 33, INK, 1)

    c.text(4, 92, "28", fbig)
    c.text(96, 62, "星期六", f20, RED)
    c.text(96, 90, "农历十月二十", f15)
    return c.save("b")


# ============================================================ D 分栏型
def scheme_d():
    """左数字栏 + 竖细线 + 右栏三行，红色短线强调"""
    c = Canvas()
    f15, f18, f24, fbig = F(REG, 15), F(REG, 18), F(REG, 24), F(BOLD, 60)

    c.vline(78, 8, 96, INK, 1)

    c.text(4, 92, "28", fbig)

    c.text(86, 22, "十一月", f18)
    c.text(EDGE_R, 22, "2026", f15, align="r")
    c.hline(86, 150, 28, RED, 2)

    c.text(86, 56, "星期六", f24, RED)
    c.text(86, 80, "农历十月二十", f15)
    c.text(86, 100, "丙午 · 北京", f15)
    return c.save("d")


# ============================================================ E 极简型
def scheme_e():
    """只有一个大数字当主角，信息全部收进顶/底两条窄带"""
    c = Canvas()
    f14, f18, fbig = F(REG, 14), F(REG, 18), F(BOLD, 68)

    c.text(W // 2, 16, "2026 年 11 月 · 丙午", f14, align="m")
    c.hline(EDGE_L, EDGE_R, 21, INK, 1)

    c.text(W // 2, 90, "28", fbig, align="m")

    c.hline(EDGE_L, EDGE_R, 95, INK, 1)
    c.text(EDGE_L, 102, "北京", f14)
    c.text(W // 2, 102, "农历十月二十", f14, align="m")
    c.text(EDGE_R, 102, "星期六", f14, RED, align="r")
    return c.save("e")


if __name__ == "__main__":
    want = sys.argv[1] if len(sys.argv) > 1 else "all"
    fns = {"a": scheme_a, "b": scheme_b, "d": scheme_d, "e": scheme_e}
    for k, fn in (fns.items() if want == "all" else [(want, fns[want])]):
        print("->", fn())
