# FPGA 工程

首次使用请看 **[完整启动流程详解](STARTUP.md)**：环境准备、只创建工程、Vivado GUI
综合/实现、配置 FPGA、DDR 检查、miniXS 下载启动，以及复位和常见问题处理。

工程、Block Design、IP 和 wrapper 全部通过 `scripts/` 下的 Tcl 创建。
`targets/<board>/` 保存实际板卡参数、DDR IP 的配置输入和 XDC；生成工程位于
仓库根 `build/fpga/<name>/`，不提交生成物。

当前基础 SoC：miniXiangShan、JTAG to AXI、2×4 AXI 矩阵、DDR、系统控制、LED GPIO、
UART Lite。默认目标为 [XC7K325T V2.1](targets/xc7k325t-v2.1/README.md)：
Vivado 2023.2、四片 x16 DDR3 共 2 GiB、25 MHz CPU/AXI、200 MHz MIG UI，
通过 AXI Clock Converter 连接两域。`targets/template/` 保留为其他板卡的空模板。

所有 Make 命令均在仓库根目录运行。加载 Vivado 2023.2 环境后，选择一种流程：

```bash
# 只创建工程，后续用 Vivado GUI 操作：
make fpga-project
```

或者，从新的生成目录直接构建 bitstream：

```bash
make fpga-bitstream JOBS=8
```

这两个入口不要连续执行；已有工程时直接打开
`build/fpga/xc7k325t-v2.1/hision_soc.xpr` 继续。`make fpga-test` 可独立执行离线检查，
`make soc-app` 编译之后通过 JTAG 下载到 DDR 的软件，两者都不会配置实板。

每个 Vivado 构建入口要求新的生成目录；详见
[构建和上板指南](../docs/howto/fpga-soc.md) 与 [架构](../docs/architecture/cpu-soc.md)。
`memory_mig7.tcl` 是可选的 7 系列适配，不指定任何具体器件或 DDR 参数。
原 `make rtl MODE=fpga` 保留 CPU 子项目原复位地址；新 SoC 使用 `make soc-rtl`。
