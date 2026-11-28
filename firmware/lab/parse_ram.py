import struct, subprocess, sys, os
NM = r"C:/devtools/xpack-arm-none-eabi-gcc-13.2.1-1.1/bin/arm-none-eabi-nm.exe"
BIN = r"C:/devtools/ram.bin"
syms = {}
for line in subprocess.run([NM, "fw.elf"], capture_output=True, text=True).stdout.splitlines():
    p = line.split()
    if len(p) == 3:
        syms[p[2]] = int(p[0], 16)
d = open(BIN, "rb").read()
base = 0x20000000
def u32(name):
    a = syms.get(name)
    if a is None: return None
    o = a - base
    return struct.unpack_from("<I", d, o)[0] if 0 <= o < len(d)-3 else None

stage = u32("g_stage")
print("stage      =", stage)
print("err        =", u32("g_err"))
print("busy0      =", u32("g_busy0"))
print("busy_ms    =", u32("g_busy_ms"))
print("ticks      =", u32("g_ticks"))
for n in ("g_busy_dn","g_busy_up","g_busy_rst","g_busy_aft"):
    v = u32(n)
    if v is not None: print("%-11s= %s" % (n, v))

fa = syms.get("g_fault")
if fa is not None:
    f = struct.unpack_from("<8I", d, fa - base)
    if f[0] == 0xC0DEF00D:
        print("--- HARDFAULT ---")
        print("CFSR   = 0x%08X" % f[1])
        print("HFSR   = 0x%08X" % f[2])
        print("MMFAR  = 0x%08X" % f[3])
        print("BFAR   = 0x%08X" % f[4])
        print("PC     = 0x%08X" % f[5])
        print("LR     = 0x%08X" % f[6])
        print("xPSR   = 0x%08X" % f[7])
        c = f[1]
        flags = []
        if c & (1 << 0):  flags.append("IBUSERR")
        if c & (1 << 1):  flags.append("PRECISERR")
        if c & (1 << 2):  flags.append("IMPRECISERR")
        if c & (1 << 3):  flags.append("UNSTKERR")
        if c & (1 << 4):  flags.append("STKERR")
        if c & (1 << 8):  flags.append("UNDEFINSTR")
        if c & (1 << 9):  flags.append("INVSTATE")
        if c & (1 << 10): flags.append("INVPC")
        if c & (1 << 15): flags.append("UNALIGNED")
        if c & (0xFF << 16): flags.append("USGFAULT")
        if c & (1 << 24): flags.append("UNALIGNED?")
        print("问题:", ", ".join(flags) if flags else "无 CFSR 位 (可能是 HFSR 里 FORCED/VECTTBL)")
