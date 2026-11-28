#!/bin/sh
# build.sh -- 编译固件
#   sh build.sh              -> fw.elf  (live.c，日历卡的实时数据版)
#   sh build.sh demo.c       -> fw.elf  (纯驱动自检图案)
#   sh build.sh card_demo.c  -> fw.elf  (硬盘信息卡，固定演示数据)
#   sh build.sh win_test.c   -> fw.elf  (开窗刷新测试)
# 源码镜像到 ASCII 路径再编译：中文路径下 GCC 偶发打不开输出文件
set -e

MAIN=${1:-live.c}
NAME=$(basename "$MAIN")
SRC="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$SRC/.." && pwd)"
BUILD=/c/devtools/epd_fw
GCC=/c/devtools/xpack-arm-none-eabi-gcc-13.2.1-1.1/bin/arm-none-eabi-gcc.exe
OBJCOPY=/c/devtools/xpack-arm-none-eabi-gcc-13.2.1-1.1/bin/arm-none-eabi-objcopy.exe

export TMP=/c/devtools/tmp TEMP=/c/devtools/tmp TMPDIR=/c/devtools/tmp
mkdir -p "$TMP" "$BUILD"

cp "$ROOT"/epd213_stm32/*.c "$ROOT"/epd213_stm32/*.h "$BUILD"/
cp "$SRC"/startup_stm32f103xb.s "$SRC"/link.ld "$SRC"/port_f103_bare.c "$SRC"/"$MAIN" "$BUILD"/
rm -f "$BUILD"/app_main.c
mv "$BUILD/$NAME" "$BUILD"/app_main.c

cd "$BUILD"
"$GCC" -mcpu=cortex-m3 -mthumb -Os -g \
    -ffunction-sections -fdata-sections \
    -I. \
    -T link.ld -nostartfiles --specs=nano.specs --specs=nosys.specs \
    -Wl,--gc-sections -Wl,-Map=fw.map \
    startup_stm32f103xb.s \
    epd213b.c epd_font.c epd_fontset.c epd_card_cal.c epd_card_hdd.c \
    port_f103_bare.c app_main.c \
    -o fw.elf

"$OBJCOPY" -O ihex   fw.elf fw.hex
"$OBJCOPY" -O binary fw.elf fw.bin

cp fw.elf fw.hex fw.bin fw.map "$SRC"/
echo "OK  main=$MAIN  flash=$(stat -c%s fw.bin) bytes"
