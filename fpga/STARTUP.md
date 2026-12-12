# XC7K325T V2.1：从创建工程到启动 miniXS

默认板卡为 XC7K325T V2.1，工具版本为 **Vivado 2023.2**。
所有 Make 命令各做一个阶段，互不代跑；前一步的文件缺失或过期时，按报错提示补做该步骤。

## 1. 生成 RTL、创建工程，然后打开 GUI

在 **Linux 终端**中按行执行。所有 `make` 都在仓库根目录运行；将 Vivado 路径替换成实际路径。

```bash
cd /nfs/home/wanghao/myWork/HisionArch
source /实际安装路径/Vivado/2023.2/settings64.sh
make deps           # 准备并核对 CPU 子模块；已准备好可跳过
make soc-config     # 只生成硬件、软件和 Tcl 共用的地址定义
make soc-rtl        # 只生成 miniXS Verilog；sbt 在这一步运行
make fpga-project   # 只创建 Vivado 工程，读取前两步的产物
vivado -mode gui /nfs/home/wanghao/myWork/HisionArch/build/fpga/xc7k325t-v2.1/hision_soc.xpr
```

**`make fpga-project` 不调用 sbt，也不生成 CPU RTL。** 已有有效配置和 RTL 时，可以只执行
这一条创建命令。创建后，在 GUI 依次操作 **Run Synthesis → Run Implementation →
Generate Bitstream**，具体检查项见第 6 节。也可以用 GUI 的 **Open Project** 打开同一 `.xpr`。

仅 `fpga-project` 要求尚未创建该工程；已有工程时直接打开它。软件编译、离线测试、
硬件下载各自独立，查看工程时不必执行。命令逐行执行，不要用 `make -j` 同时启动相邻阶段。

## 2. 每个命令负责什么

| 命令 | 只负责的工作 | 需要提前准备 |
| --- | --- | --- |
| `make deps` | 准备固定版本的 CPU 子模块并检查源码干净 | Git、可用的依赖来源 |
| `make soc-config` | 从 `hardware/soc/config/base.json` 生成地址定义 | Python 3 |
| `make soc-rtl` | 生成或按源码指纹复用 `build/rtl/soc/` 的 CPU RTL | 已准备的 CPU 子模块、SoC 配置、JDK/sbt |
| `make fpga-check` | 核对板卡参数、XDC、DDR 引脚和 MIG 配置 | Python 3、Tclsh |
| `make fpga-test` | 离线测试工作流边界、JTAG DDR 算法、DDR 校准保护模块 | Python 3、Tclsh、Verilator、C++ 工具链 |
| `make fpga-project` | 创建 BD、IP、wrapper 和 `.xpr` | 已生成的 SoC 配置与 RTL、Vivado 2023.2 |
| `make fpga-synth JOBS=8` | 在已有工程中运行综合 | 已有 `.xpr`、有效器件许可 |
| `make fpga-impl JOBS=8` | 在已有工程中布局布线，输出报告并检查时序 | 成功且未过期的综合结果 |
| `make fpga-bitstream` | 检查已有实现结果的时序并写出 `.bit` | 成功且未过期的布局布线结果 |
| `make soc-app` | 编译 UART 回显、LED 心跳程序，生成 BIN/ELF 等 | 已生成的 SoC 配置、RISC-V 工具链 |

命令是平级入口，产物有先后依赖。例如 `fpga-impl` 需要综合结果，但不会替你执行
`fpga-synth`；`fpga-bitstream` 也不会重新建工程、综合或布局布线。`fpga-test` 不调用
`fpga-check`，需要两类检查时分别执行。输入有效性检查仍会在使用文件前进行。

`JOBS=8` 只用于综合/实现的 Vivado 并行运行任务上限，不是硬件 CPU 核数。
创建工程和写 bitstream 不使用此参数，GUI 中的运行并行数在启动 run 的对话框里选择。
以上命令均不会配置实板，软件也不会自动嵌入 bitstream。

## 3. 文件在哪里

`fpga/` 保存脚本与配置，生成文件放在仓库根 `build/` 中：

| 路径（相对仓库根目录） | 用途 |
| --- | --- |
| `fpga/targets/xc7k325t-v2.1/` | 板卡参数、XDC、MIG 配置和时钟复位适配 |
| `build/soc/` | `soc-config` 生成的 `.vh`、`.h` 和 Tcl 地址定义 |
| `build/rtl/soc/` | `soc-rtl` 生成的 miniXS Verilog，复位地址 `0x80000000` |
| `build/fpga/xc7k325t-v2.1/hision_soc.xpr` | `fpga-project` 创建的 Vivado 工程 |
| `build/fpga/xc7k325t-v2.1/build-manifest.txt` | 工具、板卡、CPU 和 IP 版本记录 |
| `build/fpga/xc7k325t-v2.1/project-inputs.sha256` | 创建工程时的配置和 BD 输入指纹，后续阶段用来识别需要重建的工程 |
| `build/fpga/xc7k325t-v2.1/hision_soc.bit` | `fpga-bitstream` 写出的位流 |
| `software/apps/soc_demo/build/soc_demo.bin` | `soc-app` 编译的裸机程序，之后下载到 DDR |

正式顶层为 **`hision_soc_wrapper`**，Block Design 名为 **`hision_soc`**。
工程引用仓库源文件；迁移工程时仅复制 `.xpr` 不够。

## 4. 环境准备

### 4.1 工具与版本

先确认 `vivado -version` 显示 `2023.2`。当前服务器只找到了 2024.2，2023.2 的实际
安装路径需按本机环境填写。综合需要 Kintex-7 器件支持及覆盖 `xc7k325t` 的有效许可证。

CPU RTL 使用的 sbt 版本由 [build.properties](../project/build.properties) 固定。
首次运行 `soc-rtl` 可能获取 Scala/sbt 依赖；缺少 Java、sbt 或网络依赖时，应处理 RTL
生成环境。若 sbt 不在 PATH 中，脚本会尝试 `$HOME/sbt/bin/sbt`，也可指定：

```bash
make soc-rtl SBT=/实际路径/sbt
```

Vivado 可通过加载 `settings64.sh` 加入 PATH，也可以单独指定可执行文件：

```bash
make fpga-project VIVADO=/实际安装路径/Vivado/2023.2/bin/vivado
```

固定的 CPU 版本已包含写使能修复，`make deps` 要求子模块源码干净。
遇到子模块版本不一致或本地修改时，应先保留工作，再按
[依赖说明](../docs/howto/dependencies.md) 处理。

### 4.2 在哪台机器运行

工程可在装有工具和许可证的服务器上构建。GUI 需要桌面显示环境，如远程桌面。
Hardware Manager 的 **Auto Connect** 连接 `hw_server` 所在机器上的 JTAG；若板卡
接在另一台电脑上，在该电脑运行 `hw_server`，再用 GUI 的 **Open New Target** 连接它。
串口终端在连接 USB UART 的电脑上打开。

`jtag.tcl` 的 `attach` 读取并检查已有地址定义，不会生成配置。运行它的机器需能访问
完整仓库、匹配的 `build/soc/` 和 Python 3/Tclsh；缺少地址文件时先单独运行
`make soc-config`。

### 4.3 已完成的验证

截至 2026-12-11，配置检查、脚本测试和 DDR 校准保护仿真通过；用本机 Vivado 2024.2
辅助完成过完整 BD/IP 生成。辅助综合在开始前因缺少 `Synthesis` / `xc7k325t` 许可证失败。
目前没有指定 2023.2 的综合、实现、bitstream 或实板运行结果。下文的预期结果是验收依据。
此前 `/tmp/hision-bd-probe/` 是 2024.2 临时检查工程，正式工程应按第 1 节重新创建。

## 5. 创建工程的检查项

创建前可分别运行以下离线检查；它们不创建 Vivado 工程，也不访问真实 DDR：

```bash
make fpga-check
make fpga-test
```

按第 1 节准备配置和 RTL 后，`make fpga-project` 会导入已有 CPU RTL、生成 CPU 内部
RAM 适配、建立 MIG/时钟/复位/AXI/外设连接、分配地址并验证 BD，随后生成 IP 输出和
顶层 wrapper，保存工程并退出。

默认目标为 XC7K325T V2.1。切换板卡时，对每个 Vivado 阶段使用相同的 `TARGET=...`；
例如创建本板工程的完整写法为：

```bash
make fpga-project TARGET=fpga/targets/xc7k325t-v2.1/target.tcl
```

终端应显示 `Created .../hision_soc.xpr`。有错误退出时，先查第一处错误；目录存在不代表
创建成功。`create_project.tcl` 是会退出进程的批处理入口，不要在 GUI Tcl Console 里
直接 `source` 它；用 Make 创建，再打开 `.xpr`。

## 6. 用 Vivado GUI 控制综合、实现和生成 bitstream

### 6.1 打开与查看

在 Linux 终端运行：

```bash
vivado -mode gui /nfs/home/wanghao/myWork/HisionArch/build/fpga/xc7k325t-v2.1/hision_soc.xpr
```

也可以在 GUI 的 **Open Project** 中选择同一个文件。打开后确认：

- 器件为 `xc7k325tffg900-2`，顶层为 `hision_soc_wrapper`。
- 在 Sources 中找到并双击 `hision_soc.bd`，查看 CPU、DDR、互联和外设。
- Address Editor 中 CPU 与 JTAG 都包含 DDR `0x80000000`、范围 `2G`，以及
  系统控制 `0x40000000`、GPIO `0x40010000`、UART `0x40020000`。
- DDR 是四片 x16 的完整 64 位总线；CPU/AXI 为 25 MHz，MIG UI 为 200 MHz。

MIG 和 wrapper 已由脚本生成，无需重新手工创建。若出现 IP 升级提示，先核对是否误用了
其他 Vivado 版本。板卡的 MIG 参数和 115 个 DDR 引脚来源见
[板卡配置说明](targets/xc7k325t-v2.1/README.md)。

### 6.2 综合

在左侧 **Flow Navigator → Synthesis → Run Synthesis** 启动，选择运行并行数并等待完成。
完成后选择 **Open Synthesized Design**，检查 Messages、资源利用率和实际时钟。

若报 `Common 17-345`、找不到 `Synthesis` / `xc7k325t` 许可证，需要先配置有效许可。
这是本机辅助综合遇到的实际阻塞，修改 RTL 或换用 GUI 不能解决许可证问题。

### 6.3 实现与时序检查

点击 **Run Implementation**。完成后选择 **Open Implemented Design**，检查：

| 报告 | 关注内容 |
| --- | --- |
| Timing Summary | setup/hold 无负 slack；WNS/WHS 非负，TNS/THS 为零，并检查约束覆盖情况 |
| DRC | 没有未解决的错误，重点检查引脚、电气标准、时钟和 DDR 相关项 |
| Utilization | LUT、寄存器、BRAM、DSP 等没有超过器件资源 |
| Messages / run 日志 | 逐项确认 Critical Warning 和其他影响功能的告警 |

可在已打开 implemented design 的 **Vivado Tcl Console** 中保存报告：

```tcl
set report_dir /nfs/home/wanghao/myWork/HisionArch/build/fpga/xc7k325t-v2.1/gui-reports
file mkdir $report_dir
report_timing_summary -file [file join $report_dir timing.rpt]
report_utilization -file [file join $report_dir utilization.rpt]
report_drc -file [file join $report_dir drc.rpt]
```

GUI 流程不会执行 `run_stage.tcl` 中自定义的 setup/hold 检查逻辑，因此需要自行检查
这些报告。生成了文件并不等于时序和功能已通过，不应通过降低 DRC 严重性来绕过问题。

### 6.4 生成 bitstream

确认实现结果后点击 **Generate Bitstream**。在本工程默认 run 名称下，GUI 生成文件通常为：

```text
/nfs/home/wanghao/myWork/HisionArch/build/fpga/xc7k325t-v2.1/hision_soc.runs/impl_1/hision_soc_wrapper.bit
```

以实际 run 输出为准，修改顶层名或 run 名后文件名/目录也会变化。独立命令 `make fpga-bitstream`
则显式输出 `build/fpga/xc7k325t-v2.1/hision_soc.bit`，两种流程的文件名不同。

上述 GUI 综合、实现和位流入口对应
[AMD Vivado 2023.2 官方流程](https://docs.amd.com/r/2023.2-English/ug888-vivado-design-flows-overview-tutorial/Step-7-Synthesizing-and-Implementing-the-Design)。

## 7. 编译 miniXS 将要执行的程序

已有第 1 节生成的 SoC 配置后，在 **Linux 终端**执行；它可以与工程查看独立进行：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
make soc-app
```

默认使用 `riscv64-unknown-elf-` 工具链前缀。如需其他安装位置，可以显式指定：

```bash
make soc-app CROSS_COMPILE=/实际工具链路径/bin/riscv64-unknown-elf-
```

输出文件在 `software/apps/soc_demo/build/`：

| 文件 | 用途 |
| --- | --- |
| `soc_demo.bin` | JTAG loader 实际下载的程序镜像 |
| `soc_demo.elf` | 含符号的可执行文件，用于检查和分析，不直接交给 `load_bin` |
| `soc_demo.txt` | 反汇编 |
| `soc_demo.map` | 链接布局 |
| `soc_demo.memory.txt` | 符号地址；检查 `_start`、`_stack_top` 和 `__app_ram_end` |

`_start` 必须位于 `0x80000000`；`__app_ram_end` 是程序、BSS 和栈保留区域之后的地址，
不得超过 DDR 的结束边界 `0x100000000`。启动代码会初始化栈并清零 BSS。

`soc_demo` 使用真实 UART/LED；旧 `hello`、`coremark` 的仿真镜像不能直接替代它。
硬件使用 `soc-rtl` 模式；旧 `make rtl MODE=fpga` 的复位地址也不适用于当前启动流程。

## 8. 连接板卡并配置 FPGA

将板卡接入电源，连接 JTAG 和板载 USB UART。当前使用 JTAG 临时配置 FPGA，
没有实现 Flash 上电自启动流程。

在 Vivado GUI 中操作：

1. 选择 **Open Hardware Manager**。
2. 板卡接在当前机器时，选择 **Open Target → Auto Connect**；远程连接按第 4.2 节处理。
3. 在器件列表确认目标是实际连接的 `xc7k325t`，右键 **Program Device**。
4. Bitstream file 选择第 6 节生成的 `.bit`，点击 **Program**。
5. 等待成功并刷新器件，随后在 Tcl Console 执行 `get_hw_axis` 检查 JTAG AXI 是否出现。

连接与配置操作可参考
[AMD 2023.2 Hardware Target 连接说明](https://docs.amd.com/r/2023.2-English/ug908-vivado-programming-debugging/Opening-Hardware-Target-Connections)
和 [器件编程说明](https://docs.amd.com/r/2023.2-English/ug908-vivado-programming-debugging/Programming-the-Hardware-Device)。

**配置 `.bit` 只是建立电路。CPU 默认保持复位，还需要把 `.bin` 下载到 DDR 并设置 RUN。**
不需要用 Vitis 为这个 miniXS demo 创建 BSP；本仓库使用自己的裸机运行库和 JTAG AXI loader。

## 9. 在 Vivado 中检查 DDR、下载程序并启动

以下命令全部输入 **Vivado GUI 底部的 Tcl Console**，不是 Linux 终端。
Hardware Manager 应已连接且配置了本工程的 bitstream。按小节逐步执行，有错误时先处理再继续。

### 9.1 连接 SoC

```tcl
cd /nfs/home/wanghao/myWork/HisionArch
source fpga/scripts/jtag.tcl
get_hw_axis
hision::debug::attach fpga/targets/xc7k325t-v2.1/target.tcl
hision::debug::wait_ddr
hision::debug::status


hision::debug::load_bin software/apps/soc_demo/build/soc_demo.bin
hision::debug::status

hision::debug::run
hision::debug::status
```

`attach` 重置 JTAG AXI 主设备，读取并核对 SoC ID `0x48495331`。
首次配置 FPGA、校准完成、CPU 尚未启动时，预期状态为：

```text
ddr_ready 1 cpu_in_reset 1 bus_busy 0 run_requested 0 bus_error 0
```

| 状态字段 | 含义 |
| --- | --- |
| `ddr_ready` | 同步到 CPU 域的 DDR 校准完成信号 |
| `cpu_in_reset` | CPU 是否处于复位；下载前应为 1 |
| `bus_busy` | CPU 是否还有已选择的外部 AXI 事务 |
| `run_requested` | 系统控制寄存器中的 RUN 请求 |
| `bus_error` | CPU 收到 AXI 错误响应后的锁存标志 |

如果 `get_hw_axis` 返回多个对象，应将目标的准确名字作为 `attach` 的第二个参数：

```tcl
hision::debug::attach fpga/targets/xc7k325t-v2.1/target.tcl {从 get_hw_axis 输出中选出的准确名字}
```

### 9.2 可选：先确认系统寄存器和 LED 通路

```tcl
hision::debug::stop
format 0x%08x [hision::debug::read32 0x40000000]
hision::debug::write32 0x40000018 0x12345678
format 0x%08x [hision::debug::read32 0x40000018]
hision::debug::read32 0x40000020
format 0x%08x [hision::debug::read32 0x40000028]
hision::debug::write32 0x40010000 1
```

预期依次得到 SoC ID `0x48495331`、scratch 读回 `0x12345678`、时钟 `25000000`、
板级 IO 配置 `0x00000020`（32 路 LED、高有效）；最后一条点亮物理 **LED1/G24**。
写 `hision::debug::write32 0x40010000 0` 可关灯。这里的地址来自统一
[地址表](../hardware/soc/config/base.json)。

### 9.3 DDR 采样读写检查

```tcl
hision::debug::test_ddr
```

脚本先停核并等待 DDR 校准，再访问覆盖整个 2 GiB 地址范围的 60 个 32 位采样位置，
包括各地址位和末端 `0xfffffffc`，并测试采样 64 位字的上下两半。
成功时打印 `DDR sparse test passed`。

**这个测试会覆写采样位置，必须放在 `load_bin` 之前。** 它不是逐字测试 2 GiB 的完整
内存可靠性测试。执行后必须重新下载程序，不能直接运行之前留在 DDR 中的镜像。

### 9.4 下载程序

```tcl
hision::debug::load_bin software/apps/soc_demo/build/soc_demo.bin
hision::debug::status
```

loader 会停核、等待校准，然后从 `0x80000000` 开始按 little-endian 32 位字写入并逐字读回。
成功时打印 `Loaded and read back ... bytes at 0x80000000; CPU remains in reset`。
具体字节数随程序变化；下载结束后 `cpu_in_reset` 仍应为 1。

### 9.5 打开串口终端并启动

在连接 USB UART 的电脑上打开对应串口，参数设为：

| 参数 | 设置 |
| --- | --- |
| 波特率 | 9600 |
| 数据格式 | 8 数据位，无校验，1 停止位（8N1） |
| 流控 | 无硬件流控，无软件流控 |
| 本地回显 | 关闭，便于确认字符确实由板端回显 |

端口号以操作系统实际枚举为准，例如 Linux 的 `/dev/ttyUSB*` 或 Windows 的 `COM*`。
先打开串口再 RUN，避免错过只在启动时打印的欢迎文本。

回到 **Vivado Tcl Console**：

```tcl
hision::debug::run
hision::debug::status
```

`run` 等待校准并设置 RUN，请求 CPU 从 `0x80000000` 开始执行；它不负责下载程序。
正常运行后 `cpu_in_reset` 应为 0、`run_requested` 为 1、`ddr_ready` 为 1、
`bus_error` 为 0；`bus_busy` 随运行变化。

串口预期出现：

```text
HisionArch / miniXiangShan CPU SoC
DDR boot via JTAG. UART echo ready; LED0 is the heartbeat.
```

软件所说的 `LED0` 是 bit0，对应 `board.txt` 中的物理 **LED1/G24**。
它约每 0.5 秒翻转一次；在串口终端输入字符，应收到同一个字符的回显。
`CPU released` 提示只说明 RUN 已写入，串口、LED 和回显才是进一步的执行证据。

## 10. 修改程序、复位和再次启动

### 10.1 只修改软件

修改 `software/apps/soc_demo/main.c` 等软件文件后，在 Linux 终端重新运行：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
make soc-app
```

硬件和连接未变时，无需重新综合或配置 FPGA。在已经 attach 的 Vivado Tcl Console 中执行：

```tcl
hision::debug::load_bin software/apps/soc_demo/build/soc_demo.bin
hision::debug::run
```

`load_bin` 已包含停核步骤。不要在 CPU 正常运行时直接用 JTAG 改写其程序或数据，
CPU 缓存与 JTAG 访问之间没有自动一致性维护。

### 10.2 STOP、板级复位与重新上电

| 操作 | 影响与后续步骤 |
| --- | --- |
| `hision::debug::stop` | 等待已选择的外部事务排空后复位 CPU；不是保存现场的调试暂停。重新加载 BIN 后 RUN |
| 按下并释放 KEY1/D11 | 复位当前 SoC 和 DDR 控制器；等待重新校准，重新 attach、检查、下载并 RUN |
| DDR 校准丢失 | 保护逻辑锁存故障，复位 CPU、AXI 和 JTAG 通路；可能连 status 都无响应。按 KEY1 后恢复上述流程 |
| 重新配置 `.bit` | 重新建立硬件状态；重新 attach、检查 DDR、下载 BIN 并 RUN |
| 断电后重新上电 | 本流程未写入 Flash 自动启动镜像；重新配置 `.bit`，再下载 BIN 并 RUN |

校准信号自行恢复、`run` 或 `reset_hw_axi` 都不能清除板级保护锁存，需板级复位。
板级复位后也不要依赖 DDR 原有内容，应重新加载镜像。

当前 JTAG 功能是 AXI 总线访问，不是 RISC-V Debug Module；这里没有 GDB 单步、断点或
保存寄存器现场的暂停功能。

`bus_error` 也是锁存状态，单独 `stop` 不会将它清零；排查错误原因后，通过板级复位
清除，再重新下载和运行。

## 11. 已有工程如何继续、修改和重建

日常继续工作时，直接打开现有 `hision_soc.xpr`，在 GUI 中运行所需阶段。
如果修改了地址表，先运行 `make soc-config`，再分别更新 RTL 和软件；如果修改了
CPU/平台 Scala 配置，运行 `make soc-rtl`。变更 RAM 尺寸、板级参数或
BD 拓扑时，应从源码重新创建工程，避免仍使用旧的 IP 和连接。
重新生成 RTL 后，若 `.v` 文件集合或模块结构发生变化，也应重新创建工程；
现有 `.xpr` 不会自动导入新增文件。

后续命令会核对创建时的配置指纹。旧工程缺少 `project-inputs.sha256`，或板级配置、
地址表、BD 创建脚本及源文件集合改变时，会提示备份并重新创建工程；不会自动覆盖旧工程。

需要永久保留的 GUI 修改，应同步回 `fpga/scripts/`、板卡的 `target.tcl`、`memory.tcl`、
`board.xdc` 或 MIG 配置生成器。只保存在生成 `.bd`/`.xci` 中的改动不会被下一次脚本重建继承。

重建前关闭 GUI 并保存重要文件。以下 **Linux 终端**命令只移动该板的生成工程，保留一份
带时间戳的目录备份，然后重新创建：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
fpga_backup_dir="build/fpga/xc7k325t-v2.1.backup-$(date +%Y%m%d-%H%M%S)"
mv -- build/fpga/xc7k325t-v2.1 "$fpga_backup_dir"
make fpga-project
```

仅在原目录存在且确实需要重建时执行。工程仍引用仓库中的源文件，移动生成目录只是保存
工程产物，不是完整的源码版本快照。迁移到其他机器时，应带上完整仓库、CPU 子模块和
需要的配置文件，并优先在新位置重新生成工程。

不要把 `make clean` 当作“关闭 Vivado”或普通的重新运行步骤；它会删除根 `build/`，
其中包括生成的 Vivado 工程、RTL 和报告。

### 11.1 修复 CPU 写使能后更新已有工程

旧 CPU RTL 的 uncached store 将逐 bit 掩码截断成 AXI 字节使能。以 LED 图案的
32 位写入为例，地址 `0x40010000` 和数据 `0x183c7e66` 正确，但 WSTRB 错为
`0xff`，MMIO 适配器返回 SLVERR，导致 `bus_error=1`。正确的 WSTRB 为 `0x0f`。
JTAG 下载不经过这段 CPU 逻辑，因此 BIN 下载、读回成功不能排除此错误。
修复已包含在固定的 CPU 版本中，说明及回归测试见
[CPU 子项目说明](../hardware/cpu/README.md)。

在 **Linux 终端**中逐条运行：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
git submodule update --init --recursive -- hardware/cpu/miniXiangShan
make deps
make soc-rtl
```

更新子模块前先保存本地修改。若更新后 Verilog 文件集合与端口保持不变，可继续使用已有
`hision_soc.xpr`。在 Vivado GUI 的 **Design Runs** 中右键 `synth_1`，选择
**Reset Run**，然后依次运行 **Run Synthesis → Run Implementation → Generate
Bitstream**。也可关闭 GUI 后，逐条执行第 12 节的三个独立命令。
若还改动了板级配置或 BD，仍需按本节前面的说明重新创建工程。

在 Hardware Manager 配置新的 `.bit`，然后按第 8–9 节重新 attach、等待 DDR、
下载现有 `soc_demo.bin` 并 RUN。本次无需重编软件，但必须更换 bitstream。
预期 CPU 退出复位，`bus_error=0`，LED 显示心形并闪烁，串口输出欢迎文本。
单独 STOP 不清除旧的错误锁存；重新配置 FPGA 或按 KEY1 后才会清除。

## 12. 用独立命令逐步完成综合、实现和 bitstream

已按第 1 节创建工程后，关闭该工程的 GUI，在 **Linux 终端**中依次执行：

```bash
make fpga-synth JOBS=8
make fpga-impl JOBS=8
make fpga-bitstream
```

每条命令成功后再执行下一条。三个命令打开同一 `.xpr`，不会重建工程或代跑前序阶段。
如果已有成功且未过期的综合结果，可直接从 `fpga-impl` 开始；已有这样的实现结果时，
可直接执行 `fpga-bitstream`。输入改变后需要重新执行受影响的阶段。

实现阶段输出 `timing.rpt`、`utilization.rpt`、`drc.rpt`；位流阶段核对时序并写出：

```text
build/fpga/xc7k325t-v2.1/hision_soc.bit
```

软件用 `make soc-app` 单独编译。取得 bitstream 和 BIN 后，按第 8–9 节配置 FPGA、
检查 DDR、下载软件和 RUN。

## 13. 常见问题定位

| 现象 | 先检查什么 |
| --- | --- |
| `make` 找不到目标 | 当前目录是否为仓库根目录，而不是 `fpga/` |
| `vivado: command not found` | 是否加载了实际安装位置的 `settings64.sh`，或设置了 `VIVADO=...` |
| `Target pins Vivado 2023.2` | `command -v vivado` 和 `vivado -version` 是否指向 2023.2 |
| `Generated project already exists` | 直接打开原 `.xpr` 继续；确需重建时先按第 11 节备份 |
| 提示先执行 `make soc-config` / `make soc-rtl` | 对应产物缺失或过期；单独运行提示的命令，再重试当前步骤 |
| 综合或实现结果缺失、过期 | 单独运行 `make fpga-synth` 或 `make fpga-impl`，不会自动补做 |
| CPU 子模块校验失败、找不到 sbt | 按第 4 节处理 `deps` 或 `soc-rtl` 的工具环境 |
| `make fpga-test` 找不到 Verilator/C++ | 补齐测试工具；`make fpga-check` 可以单独完成配置检查 |
| `Common 17-345` / 无 Synthesis 许可 | 配置覆盖该工具版本和 `xc7k325t` 的有效许可证 |
| GUI 无法打开窗口 | 当前会话是否有可用桌面显示；使用远程桌面或可用的本地图形会话 |
| Hardware Manager 找不到板卡 | 电源、JTAG 线缆、驱动、hw_server 和实际接板机器是否正确 |
| `get_hw_axis` 为空 | 是否配置了本工程 bitstream、刷新了器件；检查时钟复位及 DDR 故障锁存 |
| `attach` 报 Python/文件错误 | Vivado 进程能否调用 Python3/Tclsh、访问完整仓库及匹配的 `build/soc/`；缺失时单独运行 `make soc-config` |
| SoC ID 不等于 `0x48495331` | 是否选错 JTAG AXI 对象、下载错 bitstream，或地址/总线链路异常 |
| DDR 校准超时 | 按键是否释放，时钟/复位和 MIG 配置是否正确；再查物理 DDR 连接，不能直接跳过检查 RUN |
| `status` 或 AXI 访问一直无响应 | 如果 UI 复位未释放或曾失校准，JTAG 通路本身可能被复位；按 KEY1 后重新连接。脚本的轮询超时不能中断底层阻塞的硬件事务 |
| DDR 读回不符 | 先停核并检查 DDR 校准、时序和引脚，再定位失败地址；暂不启动 CPU |
| DDR 下载/读回成功，但 RUN 后 `bus_error=1`，LED 与串口都无输出 | 旧 CPU 的写使能错误会导致首次 GPIO 写入被拒绝；按第 11.1 节更新固定 CPU 版本、生成 RTL 并重建 bitstream。若已更新，继续定位 AXI 错误响应；`bus_busy=1` 的单次采样不能单独证明死锁 |
| 下载成功但串口没有欢迎文本 | 是否执行 RUN、RUN 前是否打开正确串口、参数为 9600/8N1/无流控；再查看 CPU 状态和 LED |
| 串口乱码 | UART 配置是否与终端一致，是否仍使用旧 bitstream；系统时钟应为 25 MHz |
| 串口有重复字符 | 先关闭终端本地回显，再确认板端回显 |
| 下载后又执行 DDR 测试 | 程序可能已被采样写覆盖；重新执行 `load_bin` 后再 RUN |
| GUI 新改动下次创建后丢失 | 将需要保留的改动同步回源码 Tcl/配置/XDC，再创建工程 |

更底层的 MMIO 布局见 [地址映射](../docs/interfaces/memory-map.md)，
板卡 DDR 参数、引脚来源和验证范围见 [目标说明](targets/xc7k325t-v2.1/README.md)。
