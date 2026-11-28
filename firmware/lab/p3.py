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
print("stage   =", u32("g_stage"))
print("err     =", u32("g_err"))
print("init_ms =", u32("g_init_ms"))
print("t_start =", u32("g_t_start"), "(0xFFFF=从未进入忙)")
print("ref_ms  =", u32("g_ref_ms"))
tr = d[sy["g_trace"]-B : sy["g_trace"]-B+200]
print("节奏(100ms/点, 0=忙 1=空闲, 前 60 点=6秒):")
print("  " + "".join(str(v) for v in tr[:60]))
print("  后 60 点:")
print("  " + "".join(str(v) for v in tr[60:120]))
