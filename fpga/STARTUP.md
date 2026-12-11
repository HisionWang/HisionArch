# XC7K325T V2.1：从创建工程到启动 miniXS

本文面向“先用脚本创建工程，再用 Vivado 图形界面控制综合、实现和下载”的使用方式。
默认板卡为 XC7K325T V2.1，工具版本固定为 **Vivado 2023.2**。

板级配置见 [板卡 README](targets/xc7k325t-v2.1/README.md)，系统结构见
[CPU SoC 架构](../docs/architecture/cpu-soc.md)。

截至 2026-12-11，配置检查、脚本测试和 DDR 校准保护仿真通过；用本机的 Vivado
2024.2 辅助完成了完整 BD/IP 生成。辅助综合在开始前因缺少 `Synthesis` / `xc7k325t`
许可证失败。目前没有指定 2023.2 的综合、实现、bitstream 或实板运行结果。
下文的“预期结果”是操作时的验收依据，不是已取得的实板结果。

## 1. 只想创建工程，执行这些操作

以下命令输入 **Linux 终端**，每条单独一行，末尾不用加反斜杠 `\`。
将 `settings64.sh` 路径替换为自己的实际安装路径；当前机器没有找到 2023.2 安装目录。

```bash
cd /nfs/home/wanghao/myWork/HisionArch
source /实际安装路径/Vivado/2023.2/settings64.sh
vivado -version
make fpga-project
```

确认 `vivado -version` 显示 `2023.2`。创建成功后，在同一终端打开 GUI：

```bash
vivado -mode gui /nfs/home/wanghao/myWork/HisionArch/build/fpga/xc7k325t-v2.1/hision_soc.xpr
```

也可以启动 Vivado 2023.2，在首页选择 **Open Project**，打开这个 `.xpr`。
无需先用 **Create Project** 向导新建空工程，也无需手工添加 CPU、MIG 和 XDC。

`make fpga-project` 创建工程和 IP 输出文件后就退出，不执行综合、布局布线或配置实板。
只查看工程、连接图和源文件时，到这里即可。后续 GUI 操作见第 6 节。

## 2. 命令在哪里执行，文件在哪里生成

本文以现有仓库位置为例：

```text
/nfs/home/wanghao/myWork/HisionArch
```

所有 `make ...` 都在这个**仓库根目录**执行，不能直接在 `fpga/` 中执行。
`fpga/` 保存构建脚本和配置，Vivado 工程自动生成在根目录的 `build/` 中。
如果仓库放在另一台机器上，请将本文命令中的仓库绝对路径一起替换。

| 路径（相对仓库根目录） | 用途 |
| --- | --- |
| `fpga/targets/xc7k325t-v2.1/` | 板卡参数、非 DDR 引脚约束、MIG 配置、时钟复位适配 |
| `fpga/scripts/` | 创建工程、连接 BD、配置 FPGA、JTAG 下载启动的 Tcl 脚本 |
| `build/rtl/soc/` | 为当前 SoC 生成的 miniXS RTL，复位地址为 `0x80000000` |
| `build/soc/` | 统一地址表生成的硬件头文件、软件头文件和 Tcl 地址定义 |
| `build/fpga/xc7k325t-v2.1/hision_soc.xpr` | 正式 Vivado 工程入口 |
| `build/fpga/xc7k325t-v2.1/build-manifest.txt` | 工具版本、板卡配置、CPU 版本和 IP 版本记录 |
| `software/apps/soc_demo/build/soc_demo.bin` | 下载到 DDR、由 miniXS 执行的裸机程序 |

正式工程的顶层是 **`hision_soc_wrapper`**，Block Design 名为 **`hision_soc`**。
此前 `/tmp/hision-bd-probe/` 下的工程是临时 2024.2 检查产物，不能作为正式的
2023.2 工程继续使用。

## 3. 几个 Make 命令的区别

| 命令 | 实际工作 | 是否需要 Vivado | 是否操作实板 |
| --- | --- | --- | --- |
| `make soc-rtl` | 生成或按源码指纹复用 SoC 模式 CPU RTL | 否 | 否 |
| `make fpga-check` | 检查 target、XDC、DDR 引脚和 MIG 参数一致性 | 否 | 否 |
| `make fpga-test` | 执行 `fpga-check`，再测试 JTAG DDR 检查算法和 DDR 校准保护 RTL | 否；需要 Verilator 和 C++ 工具链 | 否 |
| `make soc-app` | 编译 UART 回显、LED 心跳裸机程序，生成 BIN/ELF/反汇编等 | 否；需要 RISC-V 工具链 | 否 |
| `make fpga-project` | 检查配置、准备 CPU RTL、创建 BD/IP/wrapper 和 `.xpr` | 是，2023.2 | 否 |
| `make fpga-synth JOBS=8` | 创建新工程并完成综合 | 是，含器件综合许可 | 否 |
| `make fpga-bitstream JOBS=8` | 创建新工程，综合、布局布线、检查时序并写出 `.bit` | 是，含器件综合许可 | 否 |

`JOBS=8` 是 Vivado `launch_runs -jobs 8` 的并行任务上限，不表示硬件 CPU 核数，
也不是每个进程固定使用 8 个线程。创建工程模式不会启动这些 runs；后续 GUI 的
并行数在 GUI 启动运行的对话框中选择。

**`fpga-project`、`fpga-synth` 和 `fpga-bitstream` 是三种独立入口，不是连续的三个阶段。**
已有 `.xpr` 时再次调用这些入口会报错，防止覆盖工程。选择 GUI 流程时，只执行
`make fpga-project`，后续在 GUI 里继续；选择全自动流程时，从全新的生成目录直接执行
`make fpga-bitstream JOBS=8`。

`make soc-app` 与硬件构建独立：只创建 Vivado 工程时不需要它，但让 CPU 执行 demo 前
必须准备好 `.bin`。软件不会自动嵌入 bitstream。

## 4. 环境准备

### 4.1 软件工具

| 工作 | 需要的工具 |
| --- | --- |
| 创建工程和生成 CPU RTL | Linux/Bash、GNU Make、Git、Python 3、Tclsh、flock、JDK、sbt、Vivado 2023.2 |
| 执行 `fpga-test` | Bash、Make、Python 3、Tclsh、Verilator、C++ 编译器；不需要 Vivado、JDK 或 sbt |
| 编译 `soc_demo` | `riscv64-unknown-elf-gcc`、`objcopy`、`objdump`、`nm` |
| 综合和实现 | Vivado 安装包含 Kintex-7 器件支持，并具备覆盖 `xc7k325t` 的有效许可证 |
| 配置实板和观察输出 | JTAG 驱动/hw_server、板卡电源、JTAG 连接、USB UART 驱动和串口终端 |

CPU 生成使用的 sbt 版本由 [build.properties](../project/build.properties) 固定。
`make fpga-project` 会自动调用 `soc-rtl`，即使已有缓存，也会检查依赖和源码指纹。
首次生成可能需要获取 Scala/sbt 依赖；不要将缺少 sbt、Java 或网络依赖误认为 Vivado 错误。

在 Linux 终端加载环境并检查：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
source /实际安装路径/Vivado/2023.2/settings64.sh
command -v vivado
vivado -version
python3 --version
java -version
make deps
```

`make deps` 检查 CPU 子模块是否存在、版本是否与父仓库固定版本一致；缺失时尝试初始化。
遇到子模块版本不一致或存在本地修改时，先保留自己的工作，再按
[依赖说明](../docs/howto/dependencies.md) 处理，不要为了通过检查直接丢弃修改。

若 sbt 不在 PATH 中，项目也会尝试 `$HOME/sbt/bin/sbt`，或可显式指定：

```bash
make fpga-project SBT=/实际路径/sbt
```

如果 Vivado 不在 PATH 中，也可给 Make 指定可执行文件；不过从已经加载
`settings64.sh` 的终端启动仍是本文推荐方式：

```bash
make fpga-project VIVADO=/实际安装路径/Vivado/2023.2/bin/vivado
```

### 4.2 在哪台机器运行

创建工程和综合可以在有完整仓库、工具和许可证的服务器上完成。GUI 需要可用的桌面显示
环境，例如服务器的远程桌面；只有普通 SSH 命令行时，直接启动 GUI 可能无法显示窗口。

Hardware Manager 的本地 **Auto Connect** 连接的是运行 `hw_server` 的机器上的 JTAG。
若 FPGA 接在另一台电脑上，应在接板电脑运行 `hw_server`，由 GUI 的 **Open New Target**
连接该服务器，或直接在接板电脑使用 Hardware Manager。串口终端在接 USB UART 的电脑上打开。

`jtag.tcl` 的 `attach` 会调用 Python 生成地址定义并读取板卡配置。因此，运行该脚本的
机器需要可访问仓库文件、Python 3/Tclsh，以及可写的 `build/soc/`；仅复制 `.bit` 和
单个 `jtag.tcl` 不够。

## 5. 创建工程并检查生成结果

先做可选的离线检查，再创建工程。以下为 **Linux 终端**命令：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
make fpga-test
make fpga-project
```

如果只需做配置检查，使用 `make fpga-check`；它不要求 Verilator。
`fpga-test` 不会访问真实 DDR，它测试的是配置、脚本算法和保护模块。

默认 `TARGET` 已选 XC7K325T V2.1。需要明确记录所选目标时，创建命令也可以写成：

```bash
make fpga-project TARGET=fpga/targets/xc7k325t-v2.1/target.tcl
```

创建流程自动完成：

1. 检查板卡文件，生成 SoC 地址定义和 CPU RTL。
2. 选择器件 `xc7k325tffg900-2`，导入 CPU、SoC 包装及内部 RAM 实现。
3. 创建 MIG、时钟、复位、DDR 校准保护、AXI 跨时钟桥及 CPU/JTAG/外设连接。
4. 分配地址，验证 BD，并核对传播后的时钟、复位极性和 AXI 位宽。
5. 生成 IP 输出文件与顶层 wrapper，保存 `.xpr` 和构建记录，然后退出。

终端应显示 `Created .../hision_soc.xpr`。若前面有错误退出，即使目录已出现，也不能
将残留工程视为创建成功；先查明第一处实际错误。

**不要在 GUI Tcl Console 中直接 `source fpga/scripts/create_project.tcl`。**
它是批处理入口，依赖 `argc/argv`，并在创建结束后执行 `exit`。使用 Make 创建，再打开
`.xpr` 即可。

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

GUI 流程不会执行 `create_project.tcl` 中自定义的 setup/hold 检查逻辑，因此需要自行检查
这些报告。生成了文件并不等于时序和功能已通过，不应通过降低 DRC 严重性来绕过问题。

### 6.4 生成 bitstream

确认实现结果后点击 **Generate Bitstream**。在本工程默认 run 名称下，GUI 生成文件通常为：

```text
/nfs/home/wanghao/myWork/HisionArch/build/fpga/xc7k325t-v2.1/hision_soc.runs/impl_1/hision_soc_wrapper.bit
```

以实际 run 输出为准，修改顶层名或 run 名后文件名/目录也会变化。默认路径的脚本全自动流程
则显式输出 `build/fpga/xc7k325t-v2.1/hision_soc.bit`，两种流程的文件名不同。

上述 GUI 综合、实现和位流入口对应
[AMD Vivado 2023.2 官方流程](https://docs.amd.com/r/2023.2-English/ug888-vivado-design-flows-overview-tutorial/Step-7-Synthesizing-and-Implementing-the-Design)。

## 7. 编译 miniXS 将要执行的程序

在 **Linux 终端**执行，可以与工程查看独立进行：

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
| 波特率 | 115200 |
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
如果修改了 CPU/平台 Scala 配置，应重新运行 `make soc-rtl`；变更 RAM 尺寸、板级参数或
BD 拓扑时，应从源码重新创建工程，避免仍使用旧的 IP 和连接。
重新生成 RTL 后，若 `.v` 文件集合或模块结构发生变化，也应重新创建工程；
现有 `.xpr` 不会自动导入新增文件。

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

## 12. 全自动构建的替代入口

如果希望把综合和实现也交给脚本，在**新的生成目录**下运行以下 Linux 命令：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
source /实际安装路径/Vivado/2023.2/settings64.sh
make fpga-test
make soc-app
make fpga-bitstream JOBS=8
```

不要先执行 `make fpga-project` 再执行这个入口。已有工程时，选择继续使用 GUI，或按
第 11 节备份生成目录后重建。

脚本将生成以下输出，但仍不会自动配置实板：

```text
build/fpga/xc7k325t-v2.1/hision_soc.bit
build/fpga/xc7k325t-v2.1/timing.rpt
build/fpga/xc7k325t-v2.1/utilization.rpt
build/fpga/xc7k325t-v2.1/drc.rpt
```

取得 bitstream 后，仍按第 8–9 节配置 FPGA、检查 DDR、下载软件和 RUN。

## 13. 常见问题定位

| 现象 | 先检查什么 |
| --- | --- |
| `make` 找不到目标 | 当前目录是否为仓库根目录，而不是 `fpga/` |
| `vivado: command not found` | 是否加载了实际安装位置的 `settings64.sh`，或设置了 `VIVADO=...` |
| `Target pins Vivado 2023.2` | `command -v vivado` 和 `vivado -version` 是否指向 2023.2 |
| `Generated project already exists` | 直接打开原 `.xpr` 继续；确需重建时先按第 11 节备份 |
| CPU 子模块校验失败、找不到 sbt | 按第 4 节处理 CPU 固定版本及 RTL 生成工具，先解决 Vivado 之前的错误 |
| `make fpga-test` 找不到 Verilator/C++ | 补齐测试工具；`make fpga-check` 可以单独完成配置检查 |
| `Common 17-345` / 无 Synthesis 许可 | 配置覆盖该工具版本和 `xc7k325t` 的有效许可证 |
| GUI 无法打开窗口 | 当前会话是否有可用桌面显示；使用远程桌面或可用的本地图形会话 |
| Hardware Manager 找不到板卡 | 电源、JTAG 线缆、驱动、hw_server 和实际接板机器是否正确 |
| `get_hw_axis` 为空 | 是否配置了本工程 bitstream、刷新了器件；检查时钟复位及 DDR 故障锁存 |
| `attach` 报 Python/文件错误 | Vivado 进程能否调用 Python3/Tclsh、访问完整仓库并写入 `build/soc/` |
| SoC ID 不等于 `0x48495331` | 是否选错 JTAG AXI 对象、下载错 bitstream，或地址/总线链路异常 |
| DDR 校准超时 | 按键是否释放，时钟/复位和 MIG 配置是否正确；再查物理 DDR 连接，不能直接跳过检查 RUN |
| `status` 或 AXI 访问一直无响应 | 如果 UI 复位未释放或曾失校准，JTAG 通路本身可能被复位；按 KEY1 后重新连接。脚本的轮询超时不能中断底层阻塞的硬件事务 |
| DDR 读回不符 | 先停核并检查 DDR 校准、时序和引脚，再定位失败地址；暂不启动 CPU |
| 下载成功但串口没有欢迎文本 | 是否执行 RUN、RUN 前是否打开正确串口、参数是否为 115200/8N1/无流控；再查看 CPU 状态和 LED |
| 串口乱码 | UART 配置是否与终端一致，是否仍使用旧 bitstream；系统时钟应为 25 MHz |
| 串口有重复字符 | 先关闭终端本地回显，再确认板端回显 |
| 下载后又执行 DDR 测试 | 程序可能已被采样写覆盖；重新执行 `load_bin` 后再 RUN |
| GUI 新改动下次创建后丢失 | 将需要保留的改动同步回源码 Tcl/配置/XDC，再创建工程 |

更底层的 MMIO 布局见 [地址映射](../docs/interfaces/memory-map.md)，
板卡 DDR 参数、引脚来源和验证范围见 [目标说明](targets/xc7k325t-v2.1/README.md)。
