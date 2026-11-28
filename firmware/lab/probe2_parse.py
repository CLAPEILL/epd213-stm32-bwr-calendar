import struct, subprocess
NM = r"C:/devtools/xpack-arm-none-eabi-gcc-13.2.1-1.1/bin/arm-none-eabi-nm.exe"
sy = {}
for l in subprocess.run([NM, "fw.elf"], capture_output=True, text=True).stdout.splitlines():
    p = l.split()
    if len(p) == 3: sy[p[2]] = int(p[0], 16)
d = open(r"C:/devtools/ram.bin", "rb").read()
B = 0x20000000
def u32(n):
    a = sy.get(n)
    return None if a is None else struct.unpack_from("<I", d, a-B)[0]
print("stage      =", u32("g_stage"))
print("复位后变空闲耗时 =", u32("g_t_ready"), "ms")
print("0x20后开始忙   =", u32("g_t_low"), "ms")
print("忙完(回空闲)   =", u32("g_t_high"), "ms")
print("低电平点数     =", u32("g_nlow"), "/1500")
a = sy["g_trace"] - B
tr = d[a:a+1500]
# 压缩显示: 每 20ms 一点, 50 点=1秒
line = "".join("#" if v else "." for v in tr[:1500])
for i in range(0, 1500, 100):
    print("%3ds %s" % (i//50, line[i:i+100]))
