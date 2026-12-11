# 系统架构

## 当前可运行部分

主仓库通过 `build.sbt` 编译 CPU 子模块与自有平台生成入口。
`emu` 模式生成 `core_top`，由 CPU 仓库的 C++ 驱动提供内存、简化 MMIO、终止协议和
NEMU 差分接入。该平台是 CPU 基线，尚无加速器或真实外设。

`compare` 模式选择 CPU 仓库的 `MiniPerfTop`，连接 CPU 基线实验的 AXI4 性能模型。
`fpga` 模式保留 CPU 子项目原 FPGA 配置。新增 `soc` 模式生成从 DDR 起始地址复位的
CPU 核，与 `hardware/soc/rtl/` 的 AXI/复位/寄存器模块集成。

## CPU SoC 起步平台

第一版为 CPU 和 JTAG AXI 双主设备，连接 AXI 矩阵、DDR、系统控制、LED 与 UART。
Vivado 项目和 IP 由 Tcl 创建；默认 XC7K325T V2.1 目标使用全部 2 GiB DDR，待实现与上板验证。详细结构与启动边界见
[CPU SoC 架构](cpu-soc.md)，构建方式见 [FPGA 指南](../howto/fpga-soc.md)。

## 目标系统（规划）

```mermaid
flowchart LR
  CPU[miniXiangShan + Cache] --> AXI[SoC AXI 互联]
  CPU -->|MMIO 配置| CTRL[加速器控制接口]
  CTRL --> ACC[加速器 + 本地缓冲]
  ACC --> DMA[DMA / 访存调度]
  DMA --> AXI
  AXI --> DDR[DDR 控制器与存储]
  AXI --> DEV[ROM / UART / 定时器 / 存储接口]
```

控制路径负责描述任务、启动与完成通知；数据路径负责批量读取、计算与写回。
共享缓冲的数据所有权和可见性通过明确协议处理。

`hardware/accelerators/` 负责计算，`hardware/memory/` 负责搬运与调度，
`hardware/soc/` 负责连接，`software/drivers/` 负责软件访问。
任务与实验配置在 `software/apps/` 和 `experiments/` 维护。

架构图表示建设目标，具体实现状态以 [status.md](../status.md) 为准。
