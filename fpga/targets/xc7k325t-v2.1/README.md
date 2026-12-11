# XC7K325T V2.1 / miniXS 全容量 DDR 目标

首次操作请从 [完整启动流程详解](../../STARTUP.md) 开始；本文集中说明板卡参数和验证范围。

目标器件为 `xc7k325tffg900-2`，构建固定使用 **Vivado 2023.2**。
miniXS、JTAG、UART 和 32 路 LED 使用 25 MHz 时钟；全部四片 x16 DDR 组成
64 位数据总线，映射 **2 GiB：`0x80000000`–`0xffffffff`**。

板卡依据为用户提供的 `hardware/board.txt`、`hardware/xc7k325t-V2.1.pdf`，以及
`hardware/第九届龙芯杯、竞业达杯参赛建议与经验总结 By 王豪.pdf` 第 55–63 页。
DDR 参数采用用户确认在该板适用的教程配置；教程中的单片 x16 示例扩展为全部四片。

## 配置与时钟

| 项目 | 本目标配置 |
| --- | --- |
| DDR 颗粒 | 四片 MT41K256M16；MIG 型号 `MT41K256M16XX-125` |
| DDR 容量与结构 | 单 rank，64 位，15 位行 / 10 位列 / 3 位 bank，合计 2 GiB |
| MIG 存储参数 | 1250 ps，800 MHz PHY，4:1，1.5 V，VCCAUX_IO 2.0 V |
| MIG AXI | 64 位数据、31 位地址、5 位 ID（CPU 4 位 ID 加矩阵 1 位主设备标识），支持窄事务供 32 位 JTAG 使用 |
| 输入时钟 | CLKP/CLKN，200 MHz 差分 |
| Clock Wizard 输出 | 100 MHz MIG system、200 MHz MIG reference、25 MHz CPU/AXI |
| MIG UI 时钟 | 200 MHz |
| 跨时钟连接 | 25 MHz AXI 矩阵通过 AXI Clock Converter 接 MIG 的 200 MHz UI |
| UART | 9600 baud，8 数据位，无校验，1 停止位 |

MIG 的 system/reference 选择 `No Buffer`，接内部时钟，不另占板外时钟引脚。
`board.xdc` 不重复创建主时钟，Clock Wizard 根据 200 MHz 输入配置生成其约束。
`axi_clock_hz` 表示 CPU、系统寄存器、GPIO 和 UART 的 **25 MHz**，不能填 MIG UI 频率。

AD12/AD11 的 MRCC 输入位于时钟区 X1Y1，该区的 MMCM/PLL 被 MIG 固定占用。
`clocking_impl.xdc` 对 Clock Wizard 的输入网使用 `CLOCK_DEDICATED_ROUTE BACKBONE`，
允许同一 CMT 列内跨区使用专用时钟骨干。该文件仅在实现阶段按 LATE 顺序加载，
不会在综合的 IP 黑盒上查询内部网络。最终仍需检查布线、时序和 DDR 校准。
LED 引脚采用 32 条显式约束，因为 Vivado 的 XDC 解析器不执行 Tcl `for` 循环。

25 MHz 下采用 9600 baud；115200 的整数分频误差超过 UART Lite 的 3% 限制。
工程生成脚本在时钟传播后读回波特率，不一致时立即报错。

## 引脚来源

LED/KEY 的编号以 `board.txt` 为准，避免与旧原理图上的编号混用。

| 顶层端口 | 封装引脚 / 来源 | 电气标准 |
| --- | --- | --- |
| `sys_clk_p` / `sys_clk_n` | AD12 / AD11，`board.txt` CLKP/CLKN | DIFF_SSTL15 |
| `resetn` | D11，`board.txt` KEY1，按下为低 | LVCMOS33 |
| `led[0]`–`led[31]` | `board.txt` LED1–LED32，逐项保持顺序 | LVCMOS33，高有效 |
| `uart_tx` | D17，原理图第 4、12 页 CP2104_RXD | LVCMOS33 |
| `uart_rx` | D18，原理图第 4、12 页 CP2104_TXD | LVCMOS33 |
| DDR 引脚 | `ddr-pins.csv` 的 115 个信号，由 MIG 配置生成约束 | 教程的 1.5 V DDR 配置 |

例如，本目标的 LED1=`G24`、KEY1=`D11`；先前仅按原理图得到的
LED1=`F12`、KEY1=`E15` 分别对应 `board.txt` 的 LED17、KEY8。
当前程序的 LED0 心跳指软件 bit0，即此目标的物理 LED1 / G24。
UART 不在 `board.txt` 中，因此仍由原理图确认其方向和引脚。

`board.xdc` 只约束非 DDR 顶层端口，DDR 的物理约束由 `mig.prj` 交给 MIG 生成。
`ddr-pins.csv` 是 DDR 引脚清单，`generate_mig.py` 用它重现 `mig.prj`。

## 构建

在仓库根目录加载 Vivado 2023.2 环境后，按行执行独立命令：

```bash
make deps
make soc-config
make soc-rtl
make fpga-check
make fpga-project
```

默认 `TARGET` 已是本板。`fpga-project` 只使用已有配置和 RTL 创建
`build/fpga/xc7k325t-v2.1/hision_soc.xpr`；它不运行 sbt，不生成 CPU RTL。
已有工程时直接打开，不重复创建。后续可用 GUI，或关闭 GUI 后依次运行：

```bash
make fpga-synth JOBS=8
make fpga-impl JOBS=8
make fpga-bitstream
```

这三个命令使用同一工程，分别综合、布局布线、写位流；缺少前序结果时直接报错，
不会自动补做。仅软件有改动时，单独执行 `make soc-app` 编译 BIN；硬件无需重建。
首次上板同样需单独执行 `make soc-app` 准备程序。

从未包含 `clocking_impl.xdc` 的旧工程升级时，先关闭 GUI，并在仓库根目录执行：

```bash
mv build/fpga/xc7k325t-v2.1 "build/fpga/xc7k325t-v2.1.backup-$(date +%Y%m%d-%H%M%S)"
make fpga-check && make fpga-project && make fpga-synth JOBS=8 && make fpga-impl JOBS=8 && make fpga-bitstream
```

备份目录保留旧工程及结果；已有地址定义、CPU RTL 和软件不需要为这次约束修复重新生成。

配置检查包括：`board.txt` 与 XDC 的 37 个外部端口、DDR 的 115 个唯一引脚、
引脚不重叠、四片 x16 容量计算、MIG/AXI 位宽和时钟配置。
该检查会拒绝错误 LED 顺序、复位引脚或缩小的 DDR 配置。

独立检查 MIG 文件是否与生成器一致：

```bash
python3 fpga/targets/xc7k325t-v2.1/generate_mig.py --check
python3 fpga/tests/check_xc7k325t.py
```

## 下载、DDR 检查和启动

在 Vivado Hardware Manager 中配置 `hision_soc.bit` 后，从仓库根目录执行：

```tcl
source fpga/scripts/jtag.tcl
hision::debug::attach fpga/targets/xc7k325t-v2.1/target.tcl
hision::debug::status
hision::debug::test_ddr
hision::debug::load_bin software/apps/soc_demo/build/soc_demo.bin
hision::debug::run
```

`test_ddr` 先停核、等待校准，再写入并读回覆盖各地址位及 2 GiB 映射末端的采样位置，
同时访问每个采样 64 位字的上下两半。它会**覆写这些位置**，必须在 `load_bin` 之前执行；
它是地址/数据连通性检查，不是逐字覆盖全部 DDR 的内存测试。

`load_bin` 下载并逐字核对镜像，随后 `run` 从 `0x80000000` 释放 CPU。
串口应出现欢迎文本，物理 LED1 周期闪烁，终端输入字符得到回显。
复位按键会复位系统，重新下载程序后再运行。构建命令不会自动配置 FPGA。

首次 DDR 校准完成后，如果校准丢失或 MIG UI 再次复位，保护逻辑会锁存故障并复位
CPU、AXI 和 JTAG 通路。此时必须按 KEY1 进行板级复位，等待重新校准，再下载程序；
校准信号自行恢复或操作 RUN 都不能清除该故障。

## 验证边界

2026-12-11 完成以下检查：

- 引脚/MIG 配置一致性、JTAG DDR 地址混叠及数据通道故障模型、DDR 校准保护
  Verilator 仿真通过；`make soc-app` 成功。现分别使用 `fpga-check` 和 `fpga-test` 执行检查。
- 本机只有 Vivado **2024.2**，用它辅助完成了整个 SoC 的 `validate_bd_design`、
  `generate_target all`、顶层 wrapper 生成，18 个 IP 均为 up-to-date。
- 生成结果确认 CPU/JTAG 均映射完整 2 GiB，MIG/CDC 使用 5 位 ID，四个复位模块极性
  正确，UART 时钟为 25 MHz；顶层端口匹配 XDC，MIG 维护请求内部接零。
- 已尝试辅助综合，但在综合开始前因缺少 `Synthesis` / `xc7k325t` 许可证失败
  （`Common 17-345`）。因此尚无综合资源、实现时序或 bitstream 结果。

构建脚本仍严格要求 **2023.2**，没有将交付目标改成辅助版本。最终需在具备许可证的
2023.2 环境中检查 BD、综合、资源、时序和 DRC，并在实板检查 DDR 校准、采样读写、
CPU 程序执行和 UART/LED。25 MHz 是 CPU 的初始约束目标，不是已测最高频率。

本次辅助检查日志在 `/tmp/hision-bd-probe/console.log`，工程在该目录的
`project/probe.xpr`，综合失败记录在 `synth-console.log` 和 `project/probe.runs/`。
这些是临时的 2024.2 检查产物；2023.2 应使用本仓库脚本重新生成工程。
