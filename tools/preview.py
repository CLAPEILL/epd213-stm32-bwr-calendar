#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
preview.py -- 把 sim.exe 渲染的 PPM 转成 PNG，并给出横版（实际观看方向）图

用法:
    py -3 tools/preview.py <in.ppm> <out_prefix> [scale]

产物:
    <out_prefix>_panel.png     面板坐标（104x212，竖着）
    <out_prefix>_land.png      横版坐标（212x104，屏横放时的样子）
"""
import struct
import sys
import zlib


def read_ppm(path):
    data = open(path, "rb").read()
    # P6\n<w> <h>\n255\n
    parts = []
    pos = 0
    while len(parts) < 4:
        while data[pos:pos + 1].isspace():
            pos += 1
        start = pos
        while not data[pos:pos + 1].isspace():
            pos += 1
        parts.append(data[start:pos])
    pos += 1
    w, h = int(parts[1]), int(parts[2])
    return w, h, data[pos:pos + w * h * 3]


def png(w, h, rgb):
    raw = bytearray()
    stride = w * 3
    for y in range(h):
        raw.append(0)
        raw += rgb[y * stride:(y + 1) * stride]

    def chunk(tag, body):
        c = tag + body
        return struct.pack(">I", len(body)) + c + struct.pack(">I", zlib.crc32(c) & 0xFFFFFFFF)

    return (b"\x89PNG\r\n\x1a\n"
            + chunk(b"IHDR", struct.pack(">IIBBBBB", w, h, 8, 2, 0, 0, 0))
            + chunk(b"IDAT", zlib.compress(bytes(raw), 6))
            + chunk(b"IEND", b""))


def main():
    ppm = sys.argv[1]
    prefix = sys.argv[2]
    w, h, px = read_ppm(ppm)          # 104 x 212，已是放大后的
    open(prefix + "_panel.png", "wb").write(png(w, h, px))
    print("%s_panel.png  %dx%d" % (prefix, w, h))

    # 面板 -> 横版：L(x,y) = P(103-y, x)
    s = w // 104
    LW, LH = 212 * s, 104 * s
    out = bytearray(LW * LH * 3)
    for y in range(LH):
        for x in range(LW):
            sx = (103 - y // s) * s + (y % s)
            sy = x
            si = (sy * w + sx) * 3
            di = (y * LW + x) * 3
            out[di:di + 3] = px[si:si + 3]
    open(prefix + "_land.png", "wb").write(png(LW, LH, bytes(out)))
    print("%s_land.png   %dx%d" % (prefix, LW, LH))


if __name__ == "__main__":
    main()
