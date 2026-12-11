# 构建和启动 FPGA SoC

具体操作先看 [完整启动流程](../../fpga/STARTUP.md)，结构见
[CPU SoC 架构](../architecture/cpu-soc.md)。默认板卡为
[XC7K325T V2.1](../../fpga/targets/xc7k325t-v2.1/README.md)，使用 Vivado 2023.2 和全部 2 GiB DDR。
`template` 仍是其他板卡的待填写模板；显式选择它时会报缺项。

## 先构建板卡无关部分

```bash
make deps
make soc-config
make soc-rtl
make soc-app
make fpga-check
make fpga-test
```

每条命令只负责一个阶段，不会调用其他 Make 目标：`deps` 准备 CPU 子模块；`soc-config`
生成共享地址定义；`soc-rtl` 生成 `build/rtl/soc/`；`soc-app` 编译
`software/apps/soc_demo/build/soc_demo.bin`。后两者读取已有配置，不代为生成配置。
`fpga-check` 核对板级配置、引脚和 MIG 输入；`fpga-test` 单独测试工作流边界、JTAG DDR
算法及 DDR 校准丢失保护逻辑，不调用 `fpga-check`。这些步骤均不需要 Vivado。

`soc_demo` 是单独的真实 UART/LED 应用，`hello`、`coremark` 使用仿真运行库。
`soc_demo` 的链接地址来自 SoC map，另预留 16 KiB 软件栈；这不是物理 DDR 容量配置。
上板前检查 `soc_demo.memory.txt` 的 `__app_ram_end` 不超过 DDR 末地址。JTAG loader
检查 BIN 长度和读回内容，不会解析 ELF 的 BSS、栈范围。二进制必须将 `_start` 放在
DDR 起始地址，不能把 ELF 文件本身作为 BIN 下载。

SoC/Vivado 流程统一使用仓库根 `build/` 交换生成文件。`make soc-rtl` 固定该路径；
旧仿真流程的 `BUILD_DIR` 自定义不影响这一约定。

## 新建板卡目标

复制 `fpga/targets/template/` 到 `fpga/targets/<board>/`，填写 `target.tcl`：

| 字段 | 填写依据 |
| --- | --- |
| `name` | 目标名称，用于生成目录 |
| `part` | 完整 FPGA part，含封装和速度等级 |
| `vivado_version` | 采用的精确 Vivado 主次版本，如工具 `version -short` 输出 |
| `axi_clock_hz` | CPU、互联和外设的实际系统时钟，单位 Hz；板级 provider 可通过 CDC 连接不同的 MIG UI 时钟 |
| `ddr_bytes` | 实际可用 DDR 映射容量，字节，V1 要求 2 的幂且不超过 2 GiB |
| `led_width` / `led_active_low` | 板载 LED 数量及点亮电平，1–32 路，极性 0 或 1 |
| `uart_baud` | 终端使用的波特率，8 数据位、无校验、1 停止位 |
| `xdc_files` | 非空 XDC 文件列表，含真实引脚、电平与输入时钟约束 |
| `implementation_xdc_files` | 可选：仅用于实现的 XDC；不参与综合，按 LATE 顺序加载，适用于链接后才存在的 IP 内部网络 |
| `memory_provider_tcl` | DDR、时钟和复位适配脚本路径 |
| `mig_prj` | 仅 MIG7 适配需要，来自实际板卡 MIG 配置的 `.prj` |

路径相对于 `target.tcl`；也可以使用绝对路径。模板不填写任何推测的资源。
MIG 文件、XDC 和板卡适配脚本是构建输入，纳入版本控制。最终 DDR 参数包含实际
存储颗粒、总线宽度、时序、时钟拓扑、引脚、复位极性及 UI 配置。

若明确选择 7 系列 MIG，可将 `memory_provider_tcl` 指向
`../../scripts/memory_mig7.tcl`，并提供 `mig_prj`。这个适配会外引 MIG 的物理接口、
输入时钟和 `sys_rst`；外部端口名由 Vivado 生成，XDC 必须对应最终 wrapper。
DDR 物理约束可能由 MIG 自动产生，仍须检查和板卡 XDC 的一致性。
这个适配不假定其他 FPGA 系列可使用 MIG7。

## 自定义 DDR 适配契约

memory provider 在当前 Block Design 中定义过程：

```tcl
proc ::hision::create_memory {cfg} {
    # 使用真实板卡配置创建 DDR IP、输入时钟/复位端口及同步复位电路。
    # 连接 DDR IP 的 AXI 时钟与复位；外引 DDR 引脚。
    # 返回以下 dict（值必须是当前 BD 中已存在的对象路径）：
    return [dict create \
        axi <DDR_AXI_slave_interface> \
        clk <fabric_clock_output_pin> \
        aresetn <synchronized_active_low_fabric_reset_pin> \
        calibrated <calibration_done_pin> \
        segment <DDR_slave_address_segment>]
}
```

AXI 接口必须支持 AXI4、窄事务和 CPU 的 64 字节 INCR burst。
返回的系统时钟频率元数据必须准确；provider 内部完成 MIG UI 到系统域的 CDC。
返回的 `aresetn` 应覆盖控制器 UI 复位和失锁/板卡复位，
至少满足所有 IP 的复位时长要求；校准丢失需要触发系统复位。实际板卡的电源、参考
时钟、DDR reset 时序由该适配负责。采用 DDR4/其他系列时，可按此契约替换控制器。

## Tcl 创建、综合和实现

准备好上面的配置和 RTL 后，加载相应 Vivado 环境，在仓库根目录逐条运行：

```bash
make fpga-project TARGET=fpga/targets/<board>/target.tcl
make fpga-synth TARGET=fpga/targets/<board>/target.tcl JOBS=8
make fpga-impl TARGET=fpga/targets/<board>/target.tcl JOBS=8
make fpga-bitstream TARGET=fpga/targets/<board>/target.tcl
```

四个命令分别是创建工程、综合、布局布线、写 bitstream，互不包含。缺少或过期的前序
产物会触发错误并提示补做步骤，不会自动代跑。`JOBS` 仅用于综合/实现的并行 runs。
不要用 `make -j` 并发执行有产物依赖的阶段。

只有 `fpga-project` 创建新工程：它使用已有 CPU RTL/地址定义，生成 CPU BRAM 适配，
实例化 IP、连接总线/时钟/复位、分配地址、校验 BD，再生成 wrapper 和 `.xpr`。
已有 `build/fpga/<name>/hision_soc.xpr` 时拒绝覆盖。它不调用 sbt，不生成 CPU RTL。
IP 的具体 VLNV 来自目标固定版本的工具，记录在 `build-manifest.txt`。

其余三个命令都打开这个已有工程。创建后也可以直接打开 `.xpr`，用 GUI 控制后续
阶段；需要保留的 GUI 修改应回写 Tcl/配置/XDC。不要让 GUI 和批处理同时修改工程。

`fpga-impl` 输出 `timing.rpt`、`utilization.rpt`、`drc.rpt` 并检查最差 setup/hold slack；
`fpga-bitstream` 重新检查已有实现结果的时序，再通过 `write_bitstream` 写出
`build/fpga/<name>/hision_soc.bit`，保留 Vivado 默认 DRC。约束覆盖、DDR 校准和功能
仍需要实际验证；脚本成功不能替代板卡验证。不提交生成的工程、IP 或位流文件。

## 配置 FPGA 和 JTAG 下载

构建命令不会自动连接或改写 FPGA。明确配置硬件时，在 Vivado Tcl Console 中执行
（参数中的硬件 target/device 可从 `get_hw_targets`、`get_hw_devices` 获取；只有一个
对象时可以省略）：

```tcl
set argv [list /absolute/path/hision_soc.bit <hardware-target-name> <fpga-device-name>]
set argc [llength $argv]
source fpga/scripts/program.tcl
source fpga/scripts/jtag.tcl
hision::debug::attach fpga/targets/<board>/target.tcl
hision::debug::status
hision::debug::test_ddr       ;# 覆写少量采样地址；先测试再下载镜像
hision::debug::load_bin software/apps/soc_demo/build/soc_demo.bin
hision::debug::run
```

也可用 `vivado -mode batch -source fpga/scripts/program.tcl -tclargs ...` 单独配置。
Hardware Manager 已连接时，直接 source `jtag.tcl` 并 attach 即可；若有多个 JTAG AXI，
将准确的 AXI 对象名作为 attach 的第二个参数。

使用板卡指定波特率打开电脑串口终端；看到欢迎文本和 LED0 心跳后，可输入字符查看
回显。外接串口的电压标准、TX/RX/GND 和 USB 桥连接按板卡原理图确定。

其他调试操作：

```tcl
hision::debug::stop             ;# 排空已选择的外部 AXI 事务，再复位 CPU
hision::debug::wait_ddr
# attach 加载了来自同一 JSON 的 map，以下用它计算地址：
set map $::hision_map
set gpio [dict get $map gpio_base]
hision::debug::read32 $gpio
hision::debug::write32 $gpio 1  ;# 这是原始 GPIO 电平；按板卡 LED 极性理解
hision::debug::status
```

CPU 处于复位时，JTAG 仍可以访问 GPIO、UART 和 DDR。下载脚本始终先停 CPU、等待校准，
按 little-endian 32 位字组装，默认每块最多 256 字（1 KiB），通过 AXI4 INCR burst
写入，再整块读回并比较所有字；尾块自动缩短，不足 4 字节的末尾补零，且不跨 4 KiB 边界。
开始下载时，在首个多字块的镜像范围内探测两个字，分别用单字读取确认写入顺序、用 burst
读取确认返回顺序，然后用真实镜像覆盖探测数据，避免写入和读回同时颠倒而误判成功。
下载结束 CPU 仍处于复位；只有全部校验通过后才执行 `hision::debug::run`。
`load_bin <path> <burst_words>` 可指定每块 1–256 字，设为 1 可回退为逐字写入/校验。
每秒报告一次下载/读回进度，结束时报告耗时。这些是主机 Tcl 脚本改动，无需重建 bitstream；
在已连接的 Vivado Tcl Console 中重新加载并 attach：

```tcl
source /home/WH/HisionArch/fpga/scripts/jtag.tcl
hision::debug::attach /home/WH/HisionArch/fpga/targets/xc7k325t-v2.1/target.tcl
hision::debug::load_bin /home/WH/HisionArch/software/apps/soc_demo/build/soc_demo.bin
# 确认上一条成功，再运行：
hision::debug::run
```

burst 上限及数据接口参考 [PG174](https://docs.amd.com/api/khub/documents/LqQTk0RcZiVWPLA84Eji0A/content)。
[UG908 写事务示例](https://docs.amd.com/r/2023.2-English/ug908-vivado-programming-debugging/Creating-and-Running-a-Write-Transaction)
与 [UG936 示例](https://docs.amd.com/r/2023.1-English/ug936-vivado-tutorial-programming-debugging/Step-2-Program-the-KC705-Board-and-Interact-with-the-JTAG-to-AXI-Master-Core)
对文本字序的描述不同，因此下载时实际探测，不依赖同向的 burst 写/读自检。
`stop` 会丢弃 CPU 内部缓存状态，不可用作保存现场的暂停；运行中 JTAG DDR 访问不一致。
软件想保留的数据应使用后续明确的缓存维护/通信协议。

板级配置已提供；验证范围以板卡 README 为准。辅助版本的 IP/BD 检查不替代指定
Vivado 2023.2 的综合、实现、DDR 校准和板端程序验证。
