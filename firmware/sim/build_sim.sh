#!/bin/sh
# build_sim.sh -- 把驱动/卡片源码镜像到 ASCII 路径下，用宿主机 gcc 渲染预览图
# 为什么要镜像：MinGW 在含中文的路径/临时目录下会 "Permission denied" 无法生成 .o
set -e

SRC="$(cd "$(dirname "$0")/.." && pwd)"     # firmware/
ROOT="$(cd "$SRC/.." && pwd)"               # 工程根
BUILD=/c/devtools/epdsim
export TMP=/c/devtools/tmp
export TEMP=/c/devtools/tmp
export TMPDIR=/c/devtools/tmp
mkdir -p "$TMP" "$BUILD/lib" "$BUILD/sim"

cp "$ROOT"/epd213_stm32/*.c "$ROOT"/epd213_stm32/*.h "$BUILD/lib/"
cp "$SRC"/sim/*.c "$BUILD/sim/"

cd "$BUILD/sim"
/c/mingw64/bin/gcc.exe -std=c99 -Wall -Wextra -O2 -I../lib \
    ../lib/epd213b.c ../lib/epd_font.c ../lib/epd_fontset.c ../lib/epd_card_cal.c \
    sim_port.c sim_main.c -o sim.exe

./sim.exe "${1:-4}" > card_ascii.txt
cp card_ascii.txt "$SRC/sim/card_ascii.txt"
cp card.ppm "$SRC/sim/card.ppm"
echo "OK -> $SRC/sim/card.ppm"
