# 三色电子墨水屏驱动 + 三个卡片示例（STM32F103 裸机）

一块来路不明的 2.x 寸 BWR 三色墨水屏（黑/白/红），卖家标"无技术支持"，没有 datasheet、
不知道驱动 IC、不知道分辨率。这个仓库是从零把它点亮的完整过程，外加三个能直接跑的应用示例。

- **纯裸机**：直接写寄存器，不用 HAL / CubeMX / 任何 SDK，固件最小 1.5 KB
- **不接串口**：数据走 ST-Link 的 SWD 口直接写进 RAM，不用装驱动、不用额外接线
- **整屏刷新 24 秒**：三色的物理极限，不是代码慢

![日历卡最终效果](images/calendar-final.png)

## 硬件

| 部件 | 型号 / 说明 |
|---|---|
| 墨水屏 | 卖家标称 **2.2 寸 BWR 三色**，实际有效像素 **104×212**，24pin FPC，面板丝印 `SE2213JS0C2`。时序与 **IL0373 系**兼容（见下）。买**裸屏**即可。[购买链接](https://e.tb.cn/h.jLahOb9ouTXSCtY?tk=nrn76S6rrcN) |
| 驱动板 | **墨水屏通用驱动板 V1.4**（68µH 升压电感 + 0.47Ω 采样电阻，3.3V 供电）。[购买链接](https://e.tb.cn/h.jMCgHo33lQR60fK?tk=wylX6Si1pax)。随屏附带的价签原装板**不用**（无升压链路，排针按价签主板定） |
| 主控 | **STM32F103C6** 最小系统板（俗称 Blue Pill）。注意标称 C8T6 的板子实际常是 **C6：32 KB Flash / 10 KB SRAM** |
| 调试器 | ST-Link V2（克隆版即可），既是烧录器也是数据通路 |
| 工具链 | `arm-none-eabi-gcc 13.2.1`（xPack）+ `OpenOCD 0.12` |

### 接线（4 线 SPI + 3 根控制线）

| 墨水屏 | STM32 | 说明 |
|---|---|---|
| SCK | **PA5** | SPI1 时钟，4.5 MHz |
| SDA / MOSI | **PA7** | SPI1 数据，只写不读 |
| CS | **PA4** | 片选，低有效 |
| DC | **PA2** | 高=数据，低=命令 |
| RST | **PA1** | 复位，低有效 |
| BUSY | **PA3** | 上拉输入，**低电平 = 忙** |

`GND` 共地，`3V3` 供电。屏的供电必须稳，升压电感虚焊会表现为"完全没反应"。

## 三个示例

同一套驱动、同一块屏，三种典型用法。三个都能独立编译烧录：

| 示例 | 主程序 | 固件 | 用来干什么 |
|---|---|---|---|
| **① 自检图案** | `firmware/demo.c` | 1.5 KB | 第一次点屏用。画边框/黑红块/横线/竖条纹，一眼看出分辨率、位序、双平面有没有串 |
| **② 硬盘信息卡** | `firmware/card_demo.c` | 3.5 KB | 212×104 横版铭牌排版，6×8 点阵字模 + 大字放大。演示"旋转层 + 双色绘制" |
| **③ 日历卡** | `firmware/live.c` | 24.9 KB | 完整应用：多字号中文字库 + 上位机（农历/星期/定位）+ 每日定时刷新 |

```sh
cd firmware
sh build.sh demo.c        # 自检图案
sh build.sh card_demo.c   # 硬盘卡
sh build.sh live.c        # 日历卡（默认）
sh flash.sh               # 烧进芯片
```

### ① 自检图案

```
┌────────────────────────┐
│ ███            红块     │  四周 2px 框 → 扫描范围对不对
│ ███                     │  黑块/红块   → 双平面数据有没有串
│ ─────────────────────── │  中间横线   → Y 方向有没有错行
│ ▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮▮  │  竖条纹     → X 方向位序（错会糊成灰）
└────────────────────────┘
```

### ② 硬盘信息卡

仿硬盘铭牌的信息卡，横版 212×104：

```
WD                                    NVMe
PC SN560
SDDPNQE-1T00-1102
──────────────────────────────────────────
CAPACITY                            FREE
954 GB                            4.2 GB
──────────────────────────────────────────
PWR ON 4.7h                      TEMP 42C
```

数据由 `epd_hdd_demo` 里的固定结构提供 —— 想接真实数据，把 `epd_hdd_info_t` 的字段填上即可
（读 NVMe SMART 需要管理员权限，Linux 下 `nvme smart-log`，Windows 下要厂商工具，故未包含采集脚本）。

### ③ 日历卡 + 上位机

![日历卡成品](images/calendar-final.png)

版式：红块月份 + 年份 + 当前位置 / 60px 粗数字日期 + 20px 红色星期（周末才红）+ 17px 农历。

上位机（`tools/upper/`）是一个本地网页，负责算农历、定位、组包、推屏：

![上位机界面](images/upper-tool.png)

```sh
tools\上位机.bat          # 打开 http://127.0.0.1:8765
```

数据不经过串口，走 SWD：

```
本机日期/位置 → 农历换算(1900-2099 表) → 120 字节结构体
   → OpenOCD halt → GDB restore 写进 STM32 的 RAM（g_live）
   → 固件发现 ver 变了 → 整屏重画（约 24 秒）
```

这样不用接线、不用装 USB 转串口的驱动，ST-Link 一条线全包。**不刷屏的时候 ST-Link 和
STM32 都可以直接拔掉**，墨水屏断电保图。

## 开发过程中踩的坑（每个都是几小时的代价）

| # | 现象 | 真相 |
|---|---|---|
| 1 | 按 122×250 送图，整幅撕裂/错位 | 实际是 **104×212**，13 字节/行 |
| 2 | 复位后永远"忙"，屏毫无反应 | **BUSY 是反极性：低=忙** |
| 3 | 每次初始化都白刷 24 秒 | `0x12` 是 **DISPLAY REFRESH**，不是软复位 |
| 4 | 想局刷提速，怎么调都是 22 秒 | **三色屏物理上不支持局刷**，开窗 24×73 也要 24275ms |
| 5 | 固件 28KB 能烧进去但跑飞 | 板子是 **C6（32KB）**，`link.ld` 写 64K 会静默溢出 |
| 6 | 红块里的白字发虚、有毛边 | 白字不能"画白"，要从红层**挖空**（红层不画=纸色） |
| 7 | 中文 10–11px 糊成一团，大字全是方块 | 中文点阵最小 **15–17px**；6×8 字模放大 4 倍必然出 4×4 方块，只能真栅格化 |
| 8 | 编译报 `Permission denied` / 打不开输出文件 | MinGW + **中文路径**，把源码镜像到 ASCII 路径再编 |

每条的现象、定位过程和修法都在 [`docs/driver-notes.md`](docs/driver-notes.md)。

## 目录结构

```
epd213_stm32/          驱动与排版（与 MCU 无关的纯 C）
  epd213b.c/.h         屏驱动：初始化、送图、刷新、像素/矩形/反白
  epd_font.c/.h        6×8 英文字模（硬盘卡用）
  epd_fontset.c/.h     多字号字库引擎（新方案，逐行紧凑位图）
  epd_fonts_data.h     三套字库：zh17(421字) / zh20 / num60
  epd_card_cal.c/.h    日历卡排版
  epd_card_hdd.c/.h    硬盘卡排版
  epd_live.h           120 字节的数据结构（与 PC 侧严格对齐）
  port_hal.c           CubeMX HAL 移植参考（可选）

firmware/
  build.sh             编译（可指定任意主程序）
  flash.sh             烧录 + 真实复位
  port_f103_bare.c     STM32F103 裸机移植层（SPI1 寄存器版）
  demo.c               示例①：自检图案
  card_demo.c          示例②：硬盘卡
  live.c               示例③：日历卡（轮询 RAM，收到新数据就重画）
  sim/                 宿主机渲染器：把同一份排版代码编译成 PC 程序出预览图
  lab/                 开发过程的实验代码（探测、开窗刷新、单色驱动等）

tools/
  gen_fonts.py         用 Windows 字体栅格化生成多字号字库
  lunar.py             农历换算（1900-2099，与 lunarday 对拍 13149 天零差异）
  push_info.py         组包 + GDB 写 RAM + 回读校验
  geoloc.py            IP 定位（多源回退）
  upper/server.py      上位机后端
  upper/ui.html        上位机界面
  design_proto.py      版式原型（PIL 直接出图，定稿后再落 C）

docs/                  硬件、驱动、字库、工具链、上位机、开发日志
images/                渲染图与界面截图
```

## 编译与烧录

```sh
# 1. 装工具链（Windows 示例，任意版本 12+ 均可）
#    https://github.com/xpack-dev-tools/arm-none-eabi-gcc-xpack/releases
#    https://github.com/xpack-dev-tools/openocd-xpack/releases
#    默认按 C:\devtools\xpack-* 找。装在别处就设环境变量，不用改代码：
#      set EPD_DEVTOOLS=D:\tools
#      set EPD_GCC=D:\tools\xpack-arm-none-eabi-gcc-13.2.1-1.1\bin
#      set EPD_OCD=D:\tools\xpack-openocd-0.12.0-6\bin\openocd.exe
#    （build.sh / flash.sh 里的路径仍需手改）

# 2. 编译
cd firmware && sh build.sh live.c

# 3. 烧录（ST-Link 接 SWD：SWDIO/SWCLK/GND/3V3）
sh flash.sh
```

Linux / macOS 下把 `build.sh`、`flash.sh`、`sim/build_sim.sh` 里的 `/c/devtools/...`
换成本机路径即可，脚本本身是 POSIX sh。

## 已知限制

- **整屏刷新固定约 24 秒**，做不了时钟、秒表这类高频刷新的东西
- **三色屏不支持局部刷新**（官方与 GxEPD2 作者均确认），不要在这上面浪费时间
- 日历卡的新数据依赖 ST-Link 在线；要彻底离线得让固件自带 RTC 走时（本仓库未实现）
- 硬盘卡的数据采集需要管理员权限，故只提供排版和固定演示数据

## License

MIT，见 [LICENSE](LICENSE)。屏幕是买来的成品，驱动时序为实测逆向所得，仅供学习参考。
