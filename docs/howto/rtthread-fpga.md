# RT-Thread FPGA SoC 移植指南

本文记录 RT-Thread 4.1.1 在 HisionArch miniXiangShan RV64 SoC 上的移植范围、硬件接口、启动流程、构建方式和验证结果。当前实现可从 FPGA SoC DDR 入口启动，使用 M 态机器定时器中断驱动 RT-Thread 时钟节拍，并通过 UART shell 与系统交互。

本次没有可用的实体 FPGA 板卡。文中的启动成功证据来自实际 CPU RTL 和行为 DDR/外设模型，**不代表 Vivado 实现或实体板启动已经验证**。DDR 校准、板级 UART 波特率、JTAG 下载和 bitstream 的最终上板确认仍待有板卡时完成。

## 移植目标与范围

目标系统为单 hart、RV64、M 态、整数指令配置 `rv64im_zicsr_zifencei`。RT-Thread 被作为独立 SoC 应用构建，从 `0x80000000` DDR 入口启动。当前 BSP 面向本仓库 FPGA SoC 的 UART、GPIO LED 和 SYSCTRL，不依赖 SBI、MMU、文件系统或堆；没有启用原子、浮点和向量扩展，也没有移植 PLIC、多 hart、中断控制器、存储启动或网络设备。

移植包含两部分：软件侧移植内核启动、线程上下文、异常入口、机器定时器、板级驱动和自检 shell；硬件侧在 SYSCTRL 增加 `mtime/mtimecmp`，接通 CPU MTIP，并更新统一地址配置、Vivado BD 和 RTL 仿真模型。详细外设地址见[SoC 地址映射](../interfaces/memory-map.md)。

## 移植工作

### 上游内核与配置

`software/apps/rtthread/vendor/` 保存官方 [RT-Thread](https://github.com/RT-Thread/rt-thread) v4.1.1 固定提交 `aab2428d4177a02cd3b0fd020e47a88de379a6ab` 的最小内核源码子集，包括 `include/` 和 `src/{clock,idle,ipc,irq,kservice,object,scheduler,thread,timer}.c`。上游 Apache-2.0 许可保留于 `vendor/LICENSE`，`vendor/SOURCE.txt` 记录版本、来源和范围，`vendor/SHA256SUMS` 固定每个导入文件的内容。构建前会自动验证清单，仓库根目录执行下列命令可独立复核：

```sh
cd software/apps/rtthread/vendor
sha256sum --check SHA256SUMS
```

`rtconfig.h` 配置 64 位单核、32 个优先级、100 Hz tick、信号量和软件定时器等功能。内核线程栈、同步对象和测试状态静态分配，启动不依赖堆分配器或文件系统。

### 启动、链接和内存

`port/start.S` 在 DDR 入口关闭全局中断、初始化 `gp` 和启动栈、清零 BSS、安装直接模式 `mtvec`，随后进入 C 语言板级启动。`port/link.ld` 将镜像链接到 SoC 配置中的 DDR 基址 `0x80000000`，并导出镜像和 RAM 边界符号。最终 `rtthread.bin` 是从该入口开始供 JTAG AXI 下载的原始二进制。

`port/context.S` 实现 M 态中断开关、线程切换、首次线程启动、陷阱入口和上下文恢复。上下文保存 x1–x31、`mepc` 与 `mstatus`，共 272 字节并保持 16 字节栈对齐；整数寄存器压力自检用于检查抢占前后的寄存器保存。`port/cpuport.c` 对接 RT-Thread 的栈构造、调度器切换钩子、机器定时器异常分发以及延迟切换标志。

### SYSCTRL 机器定时器与 MTIP

原 SoC 没有提供操作系统节拍所需的硬件定时器。现在 SYSCTRL 增加 64 位自由运行 `MTIME`（只读，偏移 `0x30`）和 64 位 `MTIMECMP`（读写，偏移 `0x38`）。系统复位时 `MTIME=0`、`MTIMECMP=0xffffffffffffffff`；每个 AXI/CPU 系统时钟周期 `MTIME` 加一。当 `MTIME >= MTIMECMP` 时，SYSCTRL 持续拉高 CPU 的 `intrpt[1]`，即机器定时器中断 MTIP。写入未来比较值可撤销中断，写入遵循 AXI 字节选通。

偏移在 `hardware/soc/config/base.json` 中作为唯一平台定义，并由 `make soc-config` 生成给软件和 RTL 的常量。`fpga/scripts/build_bd.tcl` 将 SYSCTRL 的 `timer_interrupt` 连接至 CPU。`port/board.c` 从 `CLOCK_HZ` 读取实际设计时钟，设置 100 Hz tick 的比较间隔并启用 `mie.MTIE`。处理中断时以内核之前的 deadline 为基准推进比较值；如中断延迟跨过多个周期，会为每个已过期周期增加 tick，避免系统时钟丢失。CPU 单独复位时 BSP 会在启用中断前重设比较值。

### 板级驱动、自检和 shell

`port/board.c` 初始化共享 UART、关闭 LED 输出并安装 assertion/panic 处理。串口和 LED 沿用 `software/drivers/soc/`，UART 为 9600 baud、8N1、无流控。tick 心跳线程驱动 LED。UART shell 提供 `help`、`ps`、`tick`、`test`、`led 0` 和 `led 1`。

`main.c` 创建静态 worker、shell、LED 心跳和软件定时器线程。启动自检覆盖：同优先级线程抢占及汇编寄存器保持、tick 延时、信号量超时、软件定时器回调唤醒等待线程。每项检查输出 `CHECK ... PASS`，全部通过输出 `RTTHREAD_SELFTEST PASS`；assert、异常或检查失败输出 `RTTHREAD_SELFTEST FAIL` 并停机。shell 的 `test` 命令可重复运行同一组检查。

## 构建与 RTL 验证

工具依赖为 `riscv64-unknown-elf` GNU 裸机工具链、Python 3、Java/sbt 和 Verilator。构建应用：

```sh
make soc-config
make rtthread-app
```

生成文件位于被 Git 忽略的 `software/apps/rtthread/build/`：

| 文件 | 用途 |
| --- | --- |
| `rtthread.elf` | 链接后的 ELF 镜像 |
| `rtthread.bin` | DDR/JTAG 下载的原始镜像 |
| `rtthread.hex` | 仿真镜像 |
| `rtthread.txt` | 反汇编 |
| `rtthread.map`、`rtthread.memory.txt` | 链接布局与符号信息 |

在仓库根目录运行完整 RTL 启动自检：

```sh
make rtthread-test
```

该目标重新生成 SoC 配置和 CPU RTL，构建固件及 Verilator 仿真器，再由 `software/apps/rtthread/tests/rtl_boot.py` 向实际 CPU RTL 装载 BIN。行为模型包含 DDR、AXI、UART、GPIO 和 SoC 时钟/定时器，不是软件指令级替代测试。检查要求自检 UART 输出完整、检测到 `mtimecmp` 写入和 MTIP 边沿、等待 shell 提示符后注入 `test` 并再次通过；最后屏蔽 MTIP 做负向运行，确认依赖 tick 的测试不能通过。详细 UART 记录写入忽略的 `software/apps/rtthread/build/rtl-*.log`。

本次已完成的 RTL 结果：

```text
RTTHREAD_BOOT_PASS cycles=309941 timer_edges=21 timer_writes=24
RTTHREAD_SHELL_PASS injected=test
RTTHREAD_TIMER_NEGATIVE_PASS disabled MTIP prevents tick-based scheduling
```

SYSCTRL 独立 RTL 用例覆盖计数、比较到期/撤销、复位及 64 位寄存器的字节选通。`make fpga-test` 还包含 FPGA/JTAG 构建流程和 DDR 下载算法的离线回归；它们用模拟器验证脚本逻辑，不会接触板卡，也不验证 bitstream 时序或 DDR PHY。RTL 仿真同样不能证明 Vivado 综合/布局布线、MIG 校准、板上时钟和真实串口已经工作。

## FPGA bitstream 与 JTAG 启动

需要使用包含当前 SYSCTRL 定时器 RTL 的新 bitstream。修改 RTL 或地址配置后，应重新运行平台配置和 FPGA 项目流程，再依次生成、综合、实现和写 bitstream。Vivado 2023.2 与 XC7K325T V2.1 的完整流程见[FPGA SoC 指南](fpga-soc.md)。命令如下：

```sh
make soc-config
make soc-rtl
make rtthread-app
make fpga-check
make fpga-test
make fpga-project
make fpga-synth JOBS=8
make fpga-impl JOBS=8
make fpga-bitstream
```

后四个命令分别执行独立 Vivado 阶段。Hardware Manager 下载 `build/fpga/xc7k325t-v2.1/hision_soc.bit` 后，在 Vivado Tcl Console 中运行以下流程。先打开 USB UART 终端（9600/8N1），再执行 `run`：

```tcl
source fpga/scripts/jtag.tcl
hision::debug::attach fpga/targets/xc7k325t-v2.1/target.tcl
hision::debug::wait_ddr
hision::debug::load_bin [file normalize software/apps/rtthread/build/rtthread.bin]
hision::debug::run
```

等待串口输出 `RTTHREAD_SELFTEST PASS` 和 `rt-thread>` 提示符，然后输入 `help` 或 `test`。`make rtthread-app` 只构建软件，不会生成 bitstream 或对 FPGA 编程。板卡验证目前尚未执行，因此 FPGA 首次启动仍需按此流程实测 DDR ready、JTAG 写入/读回、启动 UART、自检和 LED 心跳。

## 主要文件

| 路径 | 内容 |
| --- | --- |
| `software/apps/rtthread/vendor/` | 固定版本 RT-Thread 内核子集、许可和校验清单 |
| `software/apps/rtthread/rtconfig.h` | 内核功能配置 |
| `software/apps/rtthread/port/start.S`、`link.ld` | 裸机入口、BSS 初始化与链接布局 |
| `software/apps/rtthread/port/context.S`、`cpuport.c` | RV64 M 态上下文、异常和调度器接口 |
| `software/apps/rtthread/port/board.c`、`main.c` | 时钟/串口/LED、自检和 shell |
| `hardware/soc/rtl/hision_sysctrl.sv` | SYSCTRL 机器定时器 RTL |
| `fpga/tests/sysctrl_timer_test.cpp` | SYSCTRL timer 独立 RTL 用例 |
| `sim/soc/main.cpp`、`sim/soc/cpu_memories.tcl` | CPU RTL 外设和 FPGA RAM 延迟行为模型 |
