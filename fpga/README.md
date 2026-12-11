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

所有 Make 命令均在仓库根目录运行，每条只负责自己的阶段。加载 Vivado 2023.2 环境后：

```bash
make deps           # 首次准备 CPU 子模块
make soc-config     # 生成共享地址定义
make soc-rtl        # 用 sbt 生成 CPU RTL
make fpga-project   # 使用已有配置和 RTL 创建 Vivado 工程
```

随后打开 `build/fpga/xc7k325t-v2.1/hision_soc.xpr`，用 GUI 完成综合、实现和位流生成。
也可关闭 GUI，在同一工程上依次执行独立命令：

```bash
make fpga-synth JOBS=8
make fpga-impl JOBS=8
make fpga-bitstream
```

这些命令互不代跑；缺少前序产物时会提示补做对应步骤。仅 `fpga-project` 创建新工程，
后续阶段使用已有工程。`fpga-project` 不调用 sbt，也不生成 CPU RTL。

其他独立命令：`make fpga-check` 校验板级配置；`make fpga-test` 运行离线脚本测试与
保护逻辑仿真；`make soc-app` 使用已有地址定义编译之后下载到 DDR 的程序。
这些命令均不会配置实板。

完整操作见 [启动流程](STARTUP.md)，板卡扩展见
[构建和上板指南](../docs/howto/fpga-soc.md) 与 [架构](../docs/architecture/cpu-soc.md)。
`memory_mig7.tcl` 是可选的 7 系列适配，不指定任何具体器件或 DDR 参数。
原 `make rtl MODE=fpga` 保留 CPU 子项目原复位地址；本 SoC 使用 `make soc-rtl`。
