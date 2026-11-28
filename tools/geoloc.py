#!/usr/bin/env python3
# -*- coding: utf-8 -*-
"""
geoloc.py -- 自动读取本机所在城市（给墨水屏顶栏"当前位置"用）

为什么用 IP 定位而不是 Windows 定位服务：
    台式机没有 GPS / WiFi 扫描，Windows.Devices.Geolocation 基本必然失败；
    IP 定位在国内有两个稳定且免 key 的接口，够定位到地级市。

为什么不用 ip-api / ip.sb / ipwho：
    这台机器部分流量走代理，这几个境外接口看到的是出口节点（美国加州），
    会直接把"洛杉矶"推到屏上。ipip.net / 百度 / 淘宝 走直连，结果是对的。

三级链式回退，任何一级成功就返回：
    1. myip.ipip.net/json   {"data":{"location":["中国","山东","菏泽","","联通"]}}
    2. 百度 opendata        {"data":[{"location":"山东省菏泽市 联通"}]}
    3. 淘宝 outGetIpInfo    {"data":{"city":"菏泽","region":"山东"}}

结果缓存 6 小时（tools/loc_cache.json），断网时返回上次成功的城市。
"""
import json
import os
import re
import socket
import time
import urllib.request

TOOLS = os.path.dirname(os.path.abspath(__file__))
CACHE = os.path.join(TOOLS, "loc_cache.json")

TTL = 6 * 3600          # 缓存有效期（秒）
FALLBACK = "北京"

UA = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)"


# ---------------------------------------------------------------- 工具
def _get(url, timeout=4):
    req = urllib.request.Request(url, headers={"User-Agent": UA})
    with urllib.request.urlopen(req, timeout=timeout) as f:
        return f.read().decode("utf-8", "replace")


def clean_city(s, province=""):
    """'山东省菏泽市' / '菏泽市' / '大兴安岭地区' -> 屏上那 6 字以内能放的名字"""
    s = (s or "").strip()
    s = re.sub(r"^中国", "", s)
    if province and s.startswith(province):
        s = s[len(province):]
    # 只留汉字（去掉"联通""电信"这类运营商尾巴）
    m = re.match(r"[\u4e00-\u9fa5]+", s)
    s = m.group(0) if m else ""
    if not s:
        s = (province or "").strip()
    for suf in ("特别行政区", "自治区", "自治州", "地区", "省", "市", "盟", "区", "县"):
        if s.endswith(suf) and len(s) > len(suf) + 1:
            s = s[: -len(suf)]
            break
    return s[:6]


# ---------------------------------------------------------------- 三个数据源
def _by_ipip(timeout=4):
    d = json.loads(_get("https://myip.ipip.net/json", timeout))
    if d.get("ret") != "ok":
        raise ValueError("ipip ret=%s" % d.get("ret"))
    loc = d["data"].get("location") or []
    country = loc[0] if len(loc) > 0 else ""
    prov = loc[1] if len(loc) > 1 else ""
    city = loc[2] if len(loc) > 2 else ""
    if country and country != "中国":
        raise ValueError("出口在境外：%s" % country)
    return {"city": clean_city(city, prov) or clean_city(prov),
            "prov": prov, "ip": d["data"].get("ip", ""), "source": "ipip"}


def _public_ip(timeout=4):
    for u in ("http://ip.3322.net", "https://api.ipify.org"):
        try:
            ip = _get(u, timeout).strip()
            if re.match(r"^[0-9a-fA-F:.]{7,45}$", ip):
                return ip
        except Exception:
            continue
    return ""


def _by_baidu(timeout=4):
    ip = _public_ip(timeout)
    if not ip:
        raise ValueError("拿不到公网 IP")
    u = ("http://opendata.baidu.com/api.php?query=%s&resource_id=6006"
         "&format=json&ie=utf-8&oe=utf-8" % ip)
    d = json.loads(_get(u, timeout))
    arr = d.get("data") or []
    if not arr:
        raise ValueError("百度无结果")
    loc = arr[0].get("location", "")
    m = re.search(r"([\u4e00-\u9fa5]{2,8}?省|[^\s]{2,8}?市)", loc)
    city = clean_city(loc)
    prov = ""
    pm = re.search(r"([\u4e00-\u9fa5]{2,8}?省)", loc)
    if pm:
        prov = pm.group(1)
    return {"city": city, "prov": prov, "ip": ip, "source": "baidu"}


def _by_taobao(timeout=4):
    ip = _public_ip(timeout)
    if not ip:
        raise ValueError("拿不到公网 IP")
    u = "http://ip.taobao.com/outGetIpInfo?ip=%s&accessKey=alibaba-inc" % ip
    d = json.loads(_get(u, timeout))
    data = d.get("data") or {}
    if d.get("code") not in (0, "0", None):
        raise ValueError("淘宝 code=%s" % d.get("code"))
    city = data.get("city") or data.get("region") or ""
    if not city:
        raise ValueError("淘宝无城市")
    return {"city": clean_city(city, data.get("region", "")),
            "prov": data.get("region", ""), "ip": ip, "source": "taobao"}


SOURCES = [("ipip", _by_ipip), ("baidu", _by_baidu), ("taobao", _by_taobao)]


# ---------------------------------------------------------------- 缓存
def _read_cache():
    try:
        with open(CACHE, "r", encoding="utf-8") as f:
            d = json.load(f)
        if d.get("city"):
            return d
    except Exception:
        pass
    return {}


def _write_cache(d):
    try:
        with open(CACHE, "w", encoding="utf-8") as f:
            json.dump(d, f, ensure_ascii=False, indent=2)
    except Exception:
        pass


# ---------------------------------------------------------------- 对外
def current(force=False, ttl=TTL, timeout=4, verbose=False):
    """返回 {"city","prov","ip","source","ts","ok","err"}

    ok=False 表示这次没问到，city 是缓存或兜底值，别把它当真实位置用。
    """
    cache = _read_cache()
    fresh = cache and (time.time() - cache.get("ts", 0) < ttl)
    if fresh and not force:
        out = dict(cache)
        out["ok"] = True
        out["cached"] = True
        return out

    errs = []
    for name, fn in SOURCES:
        try:
            r = fn(timeout)
            if not r.get("city"):
                raise ValueError("空城市名")
            r.update(ts=time.time(), ok=True, err="")
            _write_cache(r)
            return r
        except Exception as e:
            errs.append("%s: %s" % (name, str(e)[:60]))
            if verbose:
                print("  [定位] %s 失败 %s" % (name, e))

    out = dict(cache) if cache else {"city": FALLBACK, "prov": "", "ip": "", "source": "fallback",
                                     "ts": 0}
    out["ok"] = False
    out["cached"] = bool(cache)
    out["err"] = "; ".join(errs)
    return out


if __name__ == "__main__":
    t0 = time.time()
    r = current(force=True, verbose=True)
    print(json.dumps(r, ensure_ascii=False, indent=2))
    print("耗时 %.2fs" % (time.time() - t0))
