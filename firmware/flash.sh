#!/bin/sh
# flash.sh -- 烧录 fw.elf 并真正复位启动
# 注意: 结尾用 "reset halt; resume"，不要用 "reset run"，后者在这块 ST-Link 克隆上
#       有时不产生真正的系统复位，RAM 里的 .data 会是脏数据。
OCD=/c/devtools/xpack-openocd-0.12.0-6/bin/openocd.exe
S=/c/devtools/xpack-openocd-0.12.0-6/openocd/scripts
ELF=${1:-fw.elf}
"$OCD" -s "$S" -f interface/stlink.cfg -f target/stm32f1x.cfg \
  -c "init; reset halt; flash write_image erase $ELF; verify_image $ELF; reset halt; resume; shutdown"
