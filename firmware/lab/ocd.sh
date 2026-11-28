#!/bin/bash
# 用法:
#   ./ocd.sh probe     只检测 ST-Link 和芯片
#   ./ocd.sh flash     烧录 fw.elf
#   ./ocd.sh regs      读诊断变量
OCD=/c/devtools/xpack-openocd-0.12.0-6/bin/openocd.exe
S=/c/devtools/xpack-openocd-0.12.0-6/openocd/scripts
NM=/c/devtools/xpack-arm-none-eabi-gcc-13.2.1-1.1/bin/arm-none-eabi-nm.exe
cd "$(dirname "$0")" || exit 1

addr() { "$NM" fw.elf | awk -v s="$1" '$3==s{print "0x"$1}'; }
A_STAGE=$(addr g_stage); A_ERR=$(addr g_err); A_B0=$(addr g_busy0)
A_BMS=$(addr g_busy_ms);  A_TICK=$(addr g_ticks)

case "$1" in
  probe)
    "$OCD" -s "$S" -f interface/stlink.cfg -f target/stm32f1x.cfg \
      -c "init; halt; echo {--- DEVICE ---}; flash probe 0; \
          echo {--- PC ---}; reg pc; reset; shutdown" 2>&1
    ;;
  flash)
    "$OCD" -s "$S" -f interface/stlink.cfg -f target/stm32f1x.cfg \
      -c "init; halt; flash write_image erase fw.elf; verify_image fw.elf; reset run; shutdown" 2>&1
    ;;
  regs)
    "$OCD" -s "$S" -f interface/stlink.cfg -f target/stm32f1x.cfg \
      -c "init; halt; \
          echo {--- g_stage ---};   mdw $A_STAGE 1; \
          echo {--- g_err ---};     mdw $A_ERR 1; \
          echo {--- g_busy0 ---};   mdw $A_B0 1; \
          echo {--- g_busy_ms ---}; mdw $A_BMS 1; \
          echo {--- g_ticks ---};   mdw $A_TICK 1; \
          resume; shutdown" 2>&1
    ;;
  *)
    echo "用法: $0 probe|flash|regs"
    ;;
esac
