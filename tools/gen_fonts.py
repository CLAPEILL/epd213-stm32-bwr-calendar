#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
gen_fonts.py -- 把 Windows 字体栅格化成点阵，生成固件用的多字号字库

为什么要多套：
    212x104 的屏想出层级感，日期得 60px、星期 20px、正文 17px。
    一套字号放不下这种对比，所以按"字体集"生成三套。

字形规格：
    每套自己算 base（基线在第几行）和 h（字高），取该套字符的墨迹并集，
    这样中文的降部、数字的下沿都不会被切掉。
    位图按 (w+7)/8 字节逐行紧凑排列，宽度按实际墨迹，不做等宽填充。

用法：
    py -3 tools/gen_fonts.py            # 生成 epd213_stm32/epd_fonts_data.h
    py -3 tools/gen_fonts.py --sheet    # 顺便出校验图
    py -3 tools/gen_fonts.py --thr 120  # 调二值化阈值（越大笔画越粗）
"""
import argparse
import os
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT_H = os.path.join(ROOT, "epd213_stm32", "epd_fonts_data.h")
SHEET_DIR = r"C:\devtools"

REG = r"C:\Windows\Fonts\msyh.ttc"
BOLD = r"C:\Windows\Fonts\msyhbd.ttc"

# ---------------------------------------------------------------- 字符集
# 日历本体：年月日、星期、农历、干支、生肖、第N天
CAL = ("年月日星期天周一二三四五六七八九十"
       "农历闰正冬腊廿卅初"
       "甲乙丙丁戊己庚辛壬癸子丑寅卯辰巳午未申酉戌亥"
       "鼠牛虎兔龙蛇马羊猴鸡狗猪"
       "第共距今还有天今明昨")

# 位置：省级行政区 + 全部地级市（自动定位可能落在任何一个地级市，
# 屏上这一格最多 6 字；万一还是缺字，push_info 会退回省名）
LOC = ("北京 上海 天津 重庆 河北 山西 辽宁 吉林 黑龙江 江苏 浙江 安徽 福建 江西 "
       "山东 河南 湖北 湖南 广东 海南 四川 贵州 云南 陕西 甘肃 青海 台湾 "
       "内蒙古 广西 西藏 宁夏 新疆 香港 澳门 "
       # 山东
       "济南 青岛 淄博 枣庄 东营 烟台 潍坊 济宁 泰安 威海 日照 临沂 德州 聊城 滨州 菏泽 "
       # 河北 / 山西 / 内蒙古
       "石家庄 唐山 秦皇岛 邯郸 邢台 保定 张家口 承德 沧州 廊坊 衡水 "
       "太原 大同 阳泉 长治 晋城 朔州 晋中 运城 忻州 临汾 吕梁 "
       "呼和浩特 包头 乌海 赤峰 通辽 鄂尔多斯 呼伦贝尔 巴彦淖尔 乌兰察布 "
       # 东北
       "沈阳 大连 鞍山 抚顺 本溪 丹东 锦州 营口 阜新 辽阳 盘锦 铁岭 朝阳 葫芦岛 "
       "长春 四平 辽源 通化 白山 松原 白城 "
       "哈尔滨 齐齐哈尔 鸡西 鹤岗 双鸭山 大庆 伊春 佳木斯 七台河 牡丹江 黑河 绥化 "
       # 华东
       "南京 无锡 徐州 常州 苏州 南通 连云港 淮安 盐城 扬州 镇江 泰州 宿迁 "
       "杭州 宁波 温州 嘉兴 湖州 绍兴 金华 衢州 舟山 台州 丽水 "
       "合肥 芜湖 蚌埠 淮南 马鞍山 淮北 铜陵 安庆 黄山 滁州 阜阳 宿州 六安 亳州 池州 宣城 "
       "福州 厦门 莆田 三明 泉州 漳州 南平 龙岩 宁德 "
       "南昌 景德镇 萍乡 九江 新余 鹰潭 赣州 吉安 宜春 抚州 上饶 "
       # 华中 / 华南
       "郑州 开封 洛阳 平顶山 安阳 鹤壁 新乡 焦作 濮阳 许昌 漯河 三门峡 南阳 商丘 信阳 周口 驻马店 "
       "武汉 黄石 十堰 宜昌 襄阳 鄂州 荆门 孝感 荆州 黄冈 咸宁 随州 "
       "长沙 株洲 湘潭 衡阳 邵阳 岳阳 常德 张家界 益阳 郴州 永州 怀化 娄底 "
       "广州 韶关 深圳 珠海 汕头 佛山 江门 湛江 茂名 肇庆 惠州 梅州 汕尾 河源 阳江 清远 东莞 中山 潮州 揭阳 云浮 "
       "南宁 柳州 桂林 梧州 北海 防城港 钦州 贵港 玉林 百色 贺州 河池 来宾 崇左 "
       "海口 三亚 儋州 "
       # 西南 / 西北
       "成都 自贡 攀枝花 泸州 德阳 绵阳 广元 遂宁 内江 乐山 南充 眉山 宜宾 广安 达州 雅安 巴中 资阳 "
       "贵阳 六盘水 遵义 安顺 毕节 铜仁 "
       "昆明 曲靖 玉溪 保山 昭通 丽江 普洱 临沧 大理 "
       "拉萨 日喀则 昌都 林芝 山南 那曲 "
       "西安 铜川 宝鸡 咸阳 渭南 延安 汉中 榆林 安康 商洛 "
       "兰州 嘉峪关 金昌 白银 天水 武威 张掖 平凉 酒泉 庆阳 定西 陇南 "
       "西宁 海东 银川 石嘴山 吴忠 固原 中卫 "
       "乌鲁木齐 克拉玛依 吐鲁番 哈密")

# 数字 / 标点（农历里的顿号、干支里的间隔、第 N 天）
SYM = "0123456789 ·/-:.,"

WDAY_ONLY = "星期一三四五六日周今十一月"

DIGITS = "0123456789"


FONTS = [
    dict(key="zh17",  font=REG,  size=17, gap=1, chars=CAL + LOC + SYM,
         desc="正文 17px：农历 / 干支 / 地点"),
    dict(key="zh20",  font=REG,  size=20, gap=1, chars=WDAY_ONLY,
         desc="星期 / 月份块 20px"),
    dict(key="num60", font=BOLD, size=60, gap=2, chars=DIGITS,
         desc="日期大数字 60px"),
]


def charset(s):
    s = set(s)
    s = {c for c in s if c not in "\t\n\r\x0b\x0c"}
    return sorted(s, key=ord)


def render_all(font, chars, thr):
    """逐个字符栅格化，返回 ([(ch, x0, y0, x1, y1, mask)], base, h)

    y0/y1 是相对基线的行号（上负下正）。base/h 取所有字符的并集，
    这样中文的降部、数字的下沿都不会被切。
    """
    PAD = 80
    BY = PAD * 2                      # 基线位置
    items = []
    for ch in chars:
        img = Image.new("L", (PAD * 3, PAD * 3), 255)
        ImageDraw.Draw(img).text((PAD, BY), ch, font=font, fill=0, anchor="ls")
        m = img.point(lambda v: 255 if v < thr else 0)
        bb = m.getbbox()
        if not bb:
            continue
        x0, y0, x1, y1 = bb
        items.append((ch, x0, y0 - BY, x1 - x0, y1 - BY, m, x0, y0))

    top = min(it[2] for it in items)
    bot = max(it[4] for it in items)
    base = -top
    h = base + bot
    return items, base, h


def build(font, size, gap, chars, thr):
    items, base, h = render_all(font, chars, thr)
    glyphs = []
    blob = bytearray()
    for ch, x0, reltop, w, relbot, m, mx0, my0 in items:
        stride = (w + 7) // 8
        off = len(blob)
        start_row = base + reltop          # 该字在字高内的首行
        for i in range(h):
            v = 0
            sy = my0 + (i - start_row)
            if my0 <= sy < my0 + (relbot - reltop):
                for j in range(w):
                    if m.getpixel((mx0 + j, sy)):
                        v |= 1 << j
            blob.extend(v.to_bytes(stride, "little"))
        glyphs.append((ord(ch), w, off))
    glyphs.sort(key=lambda g: g[0])
    return glyphs, bytes(blob), base, h


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--thr", type=int, default=118)
    ap.add_argument("--sheet", action="store_true")
    args = ap.parse_args()

    out = []
    out.append("/*")
    out.append(" * epd_fonts_data.h -- 多字号点阵字库（自动生成，别手改）")
    out.append(" *")
    out.append(" * 生成: py -3 tools/gen_fonts.py   阈值 %d" % args.thr)
    out.append(" * 每套字形位图紧凑排列，宽度按墨迹，bit0 = 最左像素。")
    out.append(" */")
    out.append("#ifndef EPD_FONTS_DATA_H")
    out.append("#define EPD_FONTS_DATA_H")
    out.append("")
    out.append('#include "epd_fontset.h"')
    out.append("")

    decls = []
    total = 0
    for f in FONTS:
        font = ImageFont.truetype(f["font"], f["size"])
        chars = charset(f["chars"])
        glyphs, blob, base, h = build(font, f["size"], f["gap"], chars, args.thr)
        total += len(blob) + len(glyphs) * 6
        print("%-6s %3d 字  字高 %2d  基线 %2d  %5.1f KB  (%s)"
              % (f["key"], len(glyphs), h, base, (len(blob) + len(glyphs) * 6) / 1024.0, f["desc"]))

        out.append("/* ---- %s：%s ---- */" % (f["key"], f["desc"]))
        out.append("static const epd_glyph_t %s_tab[] = {" % f["key"])
        line = "    "
        for cp, w, off in glyphs:
            item = "{0x%04X,%2d,%d}," % (cp, w, off)
            if len(line) + len(item) > 96:
                out.append(line)
                line = "    "
            line += item
        if line.strip():
            out.append(line)
        out.append("};")
        out.append("")
        out.append("static const uint8_t %s_bits[] = {" % f["key"])
        for i in range(0, len(blob), 20):
            out.append("    " + ",".join("0x%02X" % b for b in blob[i:i + 20]) + ",")
        out.append("};")
        out.append("")
        decls.append("const epd_fontset_t epd_fs_%s = { %d, %d, %d, %d, %s_tab, %s_bits };"
                     % (f["key"], h, base, f["gap"], len(glyphs), f["key"], f["key"]))
        out.append("")

    out.extend(decls)
    out.append("")
    out.append("#endif /* EPD_FONTS_DATA_H */")

    with open(OUT_H, "w", encoding="utf-8", newline="\n") as fp:
        fp.write("\n".join(out) + "\n")
    print("合计 %.1f KB -> %s" % (total / 1024.0, OUT_H))

    if args.sheet:
        sheet()


def sheet():
    """把三套字库并排画出来，肉眼检查有没有断笔、缺角"""
    font = ImageFont.truetype(REG, 17)
    img = Image.new("RGB", (980, 560), (246, 244, 238))
    import gen_fonts as G
    y = 8
    for f in G.FONTS:
        ft = ImageFont.truetype(f["font"], f["size"])
        chars = charset(f["chars"])
        per = 40 if f["size"] < 30 else 20
        for i in range(0, len(chars), per):
            seg = "".join(chars[i:i + per])
            ImageDraw.Draw(img).text((8, y + f["size"]), seg, font=ft, fill=(20, 20, 24), anchor="ls")
            y += f["size"] + 8
            if y > 540:
                break
        y += 10
    p = os.path.join(SHEET_DIR, "fonts_sheet.png")
    img.save(p)
    print("校验图 ->", p)


if __name__ == "__main__":
    main()
    sys.exit(0)
