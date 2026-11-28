# 工具链、烧录与"不接串口"的数据通路

## 为什么是裸机

屏的驱动只需要 SPI 加 3 根 GPIO，没用到任何外设；HAL/CubeMX 生成的工程光启动代码就
几 KB，还会带来一堆版本依赖。所以整个工程直接写寄存器：

- 72 MHz（HSE 8 MHz × 9，Flash 2 等待周期）
- SPI1 主机，`/16` 分频 → **4.5 MHz**（三色屏不需要高速，稳比快重要）
- SysTick 1 ms 时基，用于所有延时和超时
- GPIO 全部按位写 `CRL`，不用任何库

移植层只有两个文件：

| 文件 | 场景 |
|---|---|
| `firmware/port_f103_bare.c` | 本仓库用的裸机版（寄存器） |
| `epd213_stm32/port_hal.c` | 想用 CubeMX/HAL 时的参考实现 |

驱动本体 `epd213b.c` 不含任何 MCU 相关代码，只依赖这几个函数：

```c
void     epd_port_init(void);
void     epd_port_delay_ms(uint32_t ms);
uint32_t epd_port_tick_ms(void);
void     epd_port_cs(int level);
void     epd_port_dc(int level);
void     epd_port_rst(int level);
int      epd_port_busy_raw(void);          /* 返回原始电平 */
void     epd_port_spi_write(const uint8_t *buf, uint32_t len);
```

## 存储布局

STM32F103C6：**32 KB Flash / 10 KB SRAM**。`firmware/link.ld`：

```
FLASH  32K   放代码 + 字库（const，全部只读）
RAM    10K    栈 1K + .data + .bss + epd_buf(2756)
```

两个容易出错的地方：

1. **FLASH 长度必须 32K**。写成 64K 时链接器一声不吭，烧进去访问到不存在的地址会
   HardFault 或读到随机值 —— 表现是"编译没问题、烧录没问题、跑起来莫名其妙"。
2. **epd_buf 只有单平面**。10 KB 装不下两个 2756 字节的平面 + 栈，所以采用
   画一层 → 送一层 → 清空 → 画下一层的流式方案。

## 编译：为什么要把源码拷到 ASCII 路径

`firmware/build.sh` 里有一句看着奇怪的 `cp`：

```sh
BUILD=/c/devtools/epd_fw
cp "$ROOT"/epd213_stm32/*.c "$ROOT"/epd213_stm32/*.h "$BUILD"/
```

原因：工程放在含中文的路径下（`C:\Users\赵俊博\WorkBuddy\...`），MinGW 编译时会出现
`Permission denied` 或者干脆打不开输出文件。把所有源码镜像到纯 ASCII 的临时目录再编译，
问题消失。`TMP` / `TEMP` / `TMPDIR` 也要一起改，否则中间文件还是落在中文路径。

Linux/macOS 下不需要这层，把路径换成 `/tmp/xxx` 即可。

## 烧录：`reset halt; resume` 而不是 `reset run`

```sh
# firmware/flash.sh
openocd -f interface/stlink.cfg -f target/stm32f1x.cfg \
  -c "init; reset halt; flash write_image erase fw.elf; verify_image fw.elf; reset halt; resume; shutdown"
```

克隆版 ST-Link 上 `reset run` 有时**不产生真正的系统复位**：芯片看起来启动了，
但 RAM 里的 `.data` 是上一次运行的脏数据。表现是"烧了新固件但行为还是老的"。

用 `reset halt` 让芯片停下、`resume` 让它从头跑，才能保证 `.data` 被启动代码重新初始化。

## 数据通路：为什么不用串口

日期、农历、位置都在 PC 上算（农历表、定位这些在 C 里做纯属给自己找麻烦），
算完只要把几个字符串送进芯片。

常规做法是接 USB-TTL 到 USART1。但这个工程选了另一条路：**ST-Link 的 SWD 口直接写 RAM**。

```
push_info.py
  → 组 120 字节结构体（布局见 epd_live.h）
  → 起一个临时 OpenOCD，halt 住芯片
  → GDB: restore live_info.bin binary 0x20000ADC   （= &g_live）
  → GDB: x/2wx 回读校验 magic + ver
  → resume + detach，OpenOCD 退出
固件那一侧只做一件事：轮询 g_live.ver，变了就整屏重画
```

好处：

- **不用额外接线**，ST-Link 本来就是烧录器，一条线全包
- **不用装 CH340 之类的驱动**，Windows 上零配置
- 芯片被 halt 时不会读到半截数据，天然是原子的

代价：**推数据时 ST-Link 必须插着**（不刷屏时可以拔，墨水屏断电保图）。

### 踩过的坑：3333 端口抢占

上位机里有两条线程都会碰 ST-Link：一条"推送"，一条"读状态"。两个 OpenOCD 实例抢 3333
端口，后起的那个连不上，于是 `restore` **静默失败** —— 表现是"点了刷新，屏不动，
g_draws 也不涨"，没有任何报错。

修法两条：

1. 进程内加锁 `_GDB_LOCK`，所有 GDB 操作串行
2. 写完立刻 `x/2wx` 回读 magic 和 ver，不一致就重试（最多 3 次），仍失败才报错

第 2 条是关键：**不要相信写入操作会成功**，尤其是克隆版 ST-Link。

### 诊断变量

固件把状态放在几个全局变量里，OpenOCD 随时能读，不用串口打日志：

| 变量 | 含义 |
|---|---|
| `g_stage` | 当前阶段。90 = 空闲，99/98 = 出错，其他值是执行到了第几步 |
| `g_err` | 错误码，0 = 正常 |
| `g_draws` | 累计画屏次数，判断"到底刷没刷" |
| `g_ref_ms` | 上次刷新耗时（ms），三色屏正常值 23000–24500 |
| `g_ver` | 已处理的数据版本号 |

```sh
python tools/push_info.py --verify     # 推一次，等 32 秒后回读这些值
```

## 宿主机渲染器（`firmware/sim/`）

同一份排版代码（`epd_card_cal.c`）可以在 PC 上编译运行，把结果输出成 PPM/PNG：

```sh
sh firmware/sim/build_sim.sh 2      # 2 = 2 倍放大
```

这是改版式时最省时间的东西：不用每次等 24 秒刷屏，改完立刻在屏幕上看效果。
`tools/upper/server.py` 的预览图就是调它生成的。

**注意**：字库是编译进 `.exe` 的，改了 `epd_fonts_data.h` 必须重新跑 `build_sim.sh`，
否则预览用的还是旧字库（会表现为"新加的字在预览里不显示，但真机正常"）。
