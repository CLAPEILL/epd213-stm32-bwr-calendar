#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
lunar.py -- 公历 / 农历换算（1900-2099），纯 Python，无第三方依赖

数据表是流传最广的那份（1900-2099 每年一个 32 位整数）：
    bit 16      闰月是否为大月（30 天）
    bit 15..4   12 个月的大小月（1=30 天, 0=29 天）
    bit 3..0    闰月月份，0 表示无闰月

用法:
    from lunar import solar_to_lunar, format_lunar, ganzhi_year
    l = solar_to_lunar(date(2026, 11, 28))
    print(l)                 # LunarDate(2026, 10, 20, False)
    print(format_lunar(l))   # 农历十月二十
"""
import datetime

YEAR_INFO = [
    0x04bd8, 0x04ae0, 0x0a570, 0x054d5, 0x0d260, 0x0d950, 0x16554, 0x056a0, 0x09ad0, 0x055d2,
    0x04ae0, 0x0a5b6, 0x0a4d0, 0x0d250, 0x1d255, 0x0b540, 0x0d6a0, 0x0ada2, 0x095b0, 0x14977,
    0x04970, 0x0a4b0, 0x0b4b5, 0x06a50, 0x06d40, 0x1ab54, 0x02b60, 0x09570, 0x052f2, 0x04970,
    0x06566, 0x0d4a0, 0x0ea50, 0x06e95, 0x05ad0, 0x02b60, 0x186e3, 0x092e0, 0x1c8d7, 0x0c950,
    0x0d4a0, 0x1d8a6, 0x0b550, 0x056a0, 0x1a5b4, 0x025d0, 0x092d0, 0x0d2b2, 0x0a950, 0x0b557,
    0x06ca0, 0x0b550, 0x15355, 0x04da0, 0x0a5b0, 0x14573, 0x052b0, 0x0a9a8, 0x0e950, 0x06aa0,
    0x0aea6, 0x0ab50, 0x04b60, 0x0aae4, 0x0a570, 0x05260, 0x0f263, 0x0d950, 0x05b57, 0x056a0,
    0x096d0, 0x04dd5, 0x04ad0, 0x0a4d0, 0x0d4d4, 0x0d250, 0x0d558, 0x0b540, 0x0b6a0, 0x195a6,
    0x095b0, 0x049b0, 0x0a974, 0x0a4b0, 0x0b27a, 0x06a50, 0x06d40, 0x0af46, 0x0ab60, 0x09570,
    0x04af5, 0x04970, 0x064b0, 0x074a3, 0x0ea50, 0x06b58, 0x055c0, 0x0ab60, 0x096d5, 0x092e0,
    0x0c960, 0x0d954, 0x0d4a0, 0x0da50, 0x07552, 0x056a0, 0x0abb7, 0x025d0, 0x092d0, 0x0cab5,
    0x0a950, 0x0b4a0, 0x0baa4, 0x0ad50, 0x055d9, 0x04ba0, 0x0a5b0, 0x15176, 0x052b0, 0x0a930,
    0x07954, 0x06aa0, 0x0ad50, 0x05b52, 0x04b60, 0x0a6e6, 0x0a4e0, 0x0d260, 0x0ea65, 0x0d530,
    0x05aa0, 0x076a3, 0x096d0, 0x04afb, 0x04ad0, 0x0a4d0, 0x1d0b6, 0x0d250, 0x0d520, 0x0dd45,
    0x0b5a0, 0x056d0, 0x055b2, 0x049b0, 0x0a577, 0x0a4b0, 0x0aa50, 0x1b255, 0x06d20, 0x0ada0,
    0x14b63, 0x09370, 0x049f8, 0x04970, 0x064b0, 0x168a6, 0x0ea50, 0x06b20, 0x1a6c4, 0x0aae0,
    0x0a2e0, 0x0d2e3, 0x0c960, 0x0d557, 0x0d4a0, 0x0da50, 0x05d55, 0x056a0, 0x0a6d0, 0x055d4,
    0x052d0, 0x0a9b8, 0x0a950, 0x0b4a0, 0x0b6a6, 0x0ad50, 0x055a0, 0x0aba4, 0x0a5b0, 0x052b0,
    0x0b273, 0x06930, 0x07337, 0x06aa0, 0x0ad50, 0x14b55, 0x04b60, 0x0a570, 0x054e4, 0x0d160,
    0x0e968, 0x0d520, 0x0daa0, 0x16aa6, 0x056d0, 0x04ae0, 0x0a9d4, 0x0a2d0, 0x0d150, 0x0f252,
]

BASE = datetime.date(1900, 1, 31)      # 1900-01-31 = 农历 1900 年正月初一

MONTHS = ["正", "二", "三", "四", "五", "六", "七", "八", "九", "十", "冬", "腊"]
DIGITS = ["一", "二", "三", "四", "五", "六", "七", "八", "九", "十"]
GAN = "甲乙丙丁戊己庚辛壬癸"
ZHI = "子丑寅卯辰巳午未申酉戌亥"
ZODIAC = "鼠牛虎兔龙蛇马羊猴鸡狗猪"


def _leap_month(y):
    return YEAR_INFO[y - 1900] & 0xF


def _leap_days(y):
    if not _leap_month(y):
        return 0
    return 30 if (YEAR_INFO[y - 1900] & 0x10000) else 29


def _month_days(y, m):
    return 30 if (YEAR_INFO[y - 1900] & (0x10000 >> m)) else 29


def _year_days(y):
    s = sum(_month_days(y, m) for m in range(1, 13))
    return s + _leap_days(y)


class LunarDate(object):
    __slots__ = ("year", "month", "day", "leap")

    def __init__(self, year, month, day, leap=False):
        self.year, self.month, self.day, self.leap = year, month, day, leap

    def __str__(self):
        return "LunarDate(%d, %d, %d, %s)" % (self.year, self.month, self.day, self.leap)

    __repr__ = __str__


def _month_seq(year):
    """该农历年的月份序列 [(月, 是否闰月, 天数), ...]，闰月排在对应月之后"""
    leap = _leap_month(year)
    seq = []
    for m in range(1, 13):
        seq.append((m, False, _month_days(year, m)))
        if leap == m:
            seq.append((m, True, _leap_days(year)))
    return seq


def solar_to_lunar(d):
    """datetime.date -> LunarDate"""
    if not (datetime.date(1900, 1, 31) <= d <= datetime.date(2099, 12, 31)):
        raise ValueError("只支持 1900-01-31 ~ 2099-12-31")

    offset = (d - BASE).days
    year = 1900
    while year <= 2099 and offset >= _year_days(year):
        offset -= _year_days(year)
        year += 1

    for month, is_leap, n in _month_seq(year):
        if offset < n:
            return LunarDate(year, month, offset + 1, is_leap)
        offset -= n
    raise ValueError("换算失败: %s" % d)


def ganzhi_year(lunar_year):
    """干支年 + 生肖，如 ('丙午', '马')"""
    idx = (lunar_year - 4) % 60
    return GAN[idx % 10] + ZHI[idx % 12], ZODIAC[idx % 12]


def month_name(month, leap=False):
    return ("闰" if leap else "") + MONTHS[month - 1] + "月"


def day_name(day):
    if day <= 10:
        return "初" + DIGITS[day - 1]
    if day < 20:
        return "十" + DIGITS[day - 11]
    if day == 20:
        return "二十"
    if day < 30:
        return "廿" + DIGITS[day - 21]
    return "三十"


def format_lunar(l):
    """农历十月二十 / 闰六月初三"""
    return month_name(l.month, l.leap) + day_name(l.day)


if __name__ == "__main__":
    for ds in ["2026-11-28", "2026-02-17", "2025-01-01", "2024-02-10", "2027-02-06"]:
        y, m, d = map(int, ds.split("-"))
        l = solar_to_lunar(datetime.date(y, m, d))
        gz, z = ganzhi_year(l.year)
        print("%s -> %s%s%s  %s%s年" % (ds, format_lunar(l), " (闰)" if l.leap else "",
                                        "", gz, z))
