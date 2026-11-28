import struct, subprocess, os
NM = r"C:/devtools/xpack-arm-none-eabi-gcc-13.2.1-1.1/bin/arm-none-eabi-nm.exe"
sy = {}
for l in subprocess.run([NM, "fw.elf"], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) == 3:
        sy[p[2]] = int(p[0], 16)
d = open(r"C:/devtools/ram.bin", "rb").read()
BASE = 0x20000000
def u32(name, idx=None):
    a = sy.get(name)
    if a is None: return None
    off = a - BASE + (0 if idx is None else idx*4)
    if off < 0 or off+4 > len(d): return None
    return struct.unpack_from("<I", d, off)[0]
names = ["空跑","软复位0x12","PowerON0x04","写寄存器0x00/0x61",
         "UC8151(V4全套)","SSD1680(V3全套)","SSD1680+0x21/22"]
desc = [(0,0),(2,0),(2,1),(4,0),(4,1),(6,0),(6,1),(8,0),(8,1),(10,0),(11,0)]
labels = {0:"空跑(对照)",1:"空跑(反相)",2:"0x12 软复位",3:"0x12 软复位 DC反相",
          4:"0x04 PowerON",5:"0x04 PowerON DC反相",6:"0x00/0x61 写寄存器",
          7:"0x00/0x61 DC反相",8:"UC8151 V4 全套",9:"UC8151 V4 DC反相",
          10:"SSD1680 V3 全套",11:"SSD1680 +0x21/0x22"}
print("stage =", u32("g_stage"), " ticks =", u32("g_ticks"))
print("%-24s %5s %6s %8s %6s" % ("实验组","复位后","BUSY升","升高用时","窗末"))
for i in range(12):
    b0 = u32("g_r_b0", i); mx = u32("g_r_max", i); t = u32("g_r_t", i); e = u32("g_r_end", i)
    ts = "未升" if (t is None or t == 0xFFFF) else "%d ms" % t
    print("%-24s %5s %6s %8s %6s" % (labels[i], b0, "是" if mx else "否", ts, e))
