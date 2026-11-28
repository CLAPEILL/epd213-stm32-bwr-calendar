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
print("stage  =", u32("g_stage"), " err =", u32("g_err"))
print("刷新耗时 =", u32("g_ref_ms"), "ms")
