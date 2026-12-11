# miniXS 上板完整性核验

核验日期：2026-12-11。CPU 固定版本：`0e6b521d8691d6660ff6e859782e649e1cd32a51`。
板卡依据：用户提供的 `hardware/xc7k325t-V2.1.pdf`，共 18 页。

> 这是首次核验时的记录。后续用户补充了 `board.txt` 和已在本板验证的 MIG 教程，
> 工程已新增 [XC7K325T V2.1 DDR 目标](../../fpga/targets/xc7k325t-v2.1/README.md)。
> LED/KEY 编号以 `board.txt` 为准；MIG 按教程使用 1.5 V 配置并扩展为全 64 位、2 GiB。
> 下文“尚未实现”的描述保留为历史状态，当前构建和验证范围请看目标 README。

## 结论

现有工程已经实现 miniXS 裸机 SoC 的主要集成逻辑和软件启动流程，但没有完成
XC7K325T V2.1 的板级适配，不能直接生成可用 bitstream 或认定能够上板运行。
本次未发现可以确定的 CPU/自有 SoC RTL 缺模块或启动地址失配；这不等同于功能验证通过。

若目标是先验证 miniXS 执行裸机程序，建议首版增加 64 KiB AXI BRAM 存储目标，
保留 JTAG、系统控制、UART 和一个 LED。该 BRAM 目标目前尚未实现。
若沿用现有 DDR 方案，则需要实际板卡的 MIG 配置、DDR 参数、电压确认和校准验证。

## 已有组件和边界

| 项目 | 核验结果 | 代码依据 |
| --- | --- | --- |
| CPU FPGA 生成 | `soc` 模式关闭差分和行为 RAM，复位地址为 `0x80000000` | `hardware/platform/src/main/scala/hisionarch/platform/Generate.scala` |
| CPU AXI/复位控制 | 等待 RUN 和存储就绪；停止时排空已选中的外部事务 | `hardware/soc/rtl/hision_cpu_axi.sv` |
| 系统控制 | ID、RUN、状态、scratch、时钟频率和 LED 配置信息 | `hardware/soc/rtl/hision_sysctrl.sv` |
| 外设适配 | 64 位 CPU 总线到 32 位 IP 寄存器；逻辑步长 8 字节 | `hardware/soc/rtl/hision_mmio32.sv` |
| AXI/IP 集成 | Tcl 描述了 CPU/JTAG 两主、存储/系统控制/GPIO/UART 四从 | `fpga/scripts/build_bd.tcl` |
| CPU 内部 RAM | 按生成 RTL 提取尺寸，L1/BPU 一拍，L2 两拍 | `fpga/scripts/cpu_memories.tcl` |
| 裸机软件 | 初始化栈/BSS，UART 欢迎文本和回显，LED 心跳 | `software/runtime/soc/`、`software/drivers/soc/`、`software/apps/soc_demo/` |
| 下载和启动 | 停核、等待校准、BIN 下载并读回、设置 RUN | `fpga/scripts/jtag.tcl` |

CPU 中断输入接零，当前软件采用轮询。PLIC、外部定时器中断、RISC-V Debug Module、
独立 Flash 启动并未形成完整系统；它们不是当前 UART/LED 裸机目标的必需组件。
JTAG 是总线访问主设备，不支持 GDB 单步/断点；停止操作是复位重启，不保存缓存和现场。

## 板卡资源

下表为原理图连接核对结果，尚未与实板或厂家 XDC 交叉确认。

| 资源 | 原理图信息 | 页码 |
| --- | --- | --- |
| FPGA | XC7K325T-2FFG900I；Vivado part 名需用所选工具确认 | 2、4、5 |
| 独立时钟 | Y1，125 MHz 单端，经 R14 接 D12 | 4 |
| DDR 输入时钟 | XT3，200 MHz 差分，`sysclk_p=AD12`、`sysclk_n=AD11` | 5 |
| DDR | M1–M4 标 MT41K256M16TW，64 位数据；按容量标识推算合计 2 GiB，未标完整速度后缀 | 9、10 |
| DDR Bank | 地址/控制在 Bank33，数据在 Bank34、Bank32 | 5 |
| UART | CP2104；FPGA TX=D17（CP2104_RXD），FPGA RX=D18（CP2104_TXD） | 4、12 |
| 单灯验证 | LED1=F12，高电平点亮，可令软件 LED0 映射此灯 | 4、13 |
| 复位候选 | K1/KEY1，按下接地；FPGA 连接页给出 E15 | 4、16 |

需要在板级适配时处理的具体问题：

- 第 16 页 KEY1 附近的 `FPGA_PIN A27` 注释与第 4 页实际 KEY1 网连接 E15 不一致。
  不应直接复制这些文字注释作为约束，需用连接页、厂家约束和实板确认。
- 第 18 页 DDR 供电网名为 `VCC1V5`，但 U11 电源电路标注 1.35 V。
  DDR/MIG 的电压配置必须结合实板测量或 BOM 确认，不能仅根据网名填写。
- UART 所在 Bank17 使用 VADJ1，LED1/125 MHz 所在 Bank18 使用 VCC3V3（第 7 页）。
  约束中的 I/O 电平应与实板供电一致。
- 200 MHz 输入时钟不是 CPU/AXI 时钟。当前所有逻辑共用 MIG UI 时钟，
  `axi_clock_hz` 必须填生成 MIG 的实际 UI 频率；CPU 是否满足该频率需布局布线确认。

## 当前阻塞项

1. `fpga/targets/` 只有空模板，没有该板的 target、XDC 和 MIG `.prj`。
2. 现有 MIG7 provider 需要真实 DDR 配置，还未验证其生成端口、时钟/复位和维护请求连接。
3. 当前 PATH 中未发现 Vivado，尚不能核验 IP 属性、BD、综合、实现和时序。
4. 没有完整 SoC 动态仿真、DDR 校准或上板执行证据。

`make fpga-check` 实际失败并列出缺项：`name`、`part`、`vivado_version`、
`axi_clock_hz`、`ddr_bytes`、`led_width`、`led_active_low`、`uart_baud`、
`xdc_files`、`memory_provider_tcl`。该失败是模板检查的预期行为。

## 本次实际验证

- `make soc-rtl` 成功：源码指纹匹配，复用了已有 SoC RTL；本次没有重新执行 Scala elaboration。
- 检查生成 `IFU.v` 的复位值为 `64'h80000000`，生成记录和 CPU 子模块版本一致。
- Tcl 生成实际需要的六种 CPU RAM 定义，对 CPU 包装、SoC 模式 CPU RTL 和 RAM
  执行 Verilator lint 成功；系统控制和外设适配 lint 成功，仅有未使用字段等告警。
- `make soc-app` 成功；另在 `/tmp` 独立构建地址文件和应用，编译、链接、BIN 和反汇编成功。
  本次 GCC 15.1.0 产物入口为 `0x80000000`，BIN 868 字节，
  `__app_ram_end=0x80004370`，包含预留栈的地址跨度为 17,264 字节。
- 用模拟读写函数检查原 JTAG Tcl 的 217 个 32 位字下载/读回和 RUN 序列成功。
  该检查只覆盖脚本算法，不覆盖 Hardware Manager、真实 AXI 或 FPGA。

没有运行 Vivado、配置 FPGA 或宣称程序已在板端执行。

## 首版 miniXS 验证建议

最小新增配置：125 MHz 输入经 Clock Wizard 生成约 25 MHz 起步的系统时钟，
同步复位，miniXS + 现有 AXI 矩阵 + 64 KiB AXI BRAM + JTAG + UART + 一个 LED。
25 MHz 是初始约束目标，不是已验证可达频率。程序存储仍映射到 `0x80000000`，
provider 的 `calibrated` 接口改为存储/时钟复位就绪指示。

当前 demo 的代码和栈可放入 64 KiB。按生成 RTL 的实际实例统计，CPU RAM 为
28 个实例、有效容量 219 KiB；考虑宽深度碎片，粗估约 110–116 个 BRAM36 等效资源，
64 KiB 的 64 位程序存储再需约 16 个。该估算不包含其他逻辑/队列/IP，不能替代综合结果。
XC7K325T 的器件规格为 445 个 36 Kb BRAM，来源为
[AMD DS180，表 6](https://docs.amd.com/api/khub/documents/2LByHkO~nSZXcei2D55fTg/content#page=4)。

建议验收顺序：

1. BD/IP 生成、综合、实现、资源和时序检查通过。
2. 上板后 JTAG 读到 SoC ID，scratch 可读写，CPU 保持复位。
3. JTAG 对程序存储进行读写验证，再下载并核对 BIN。
4. 释放 CPU，串口出现欢迎文本，LED 周期闪烁，输入字符得到回显。
5. 增加算术、访存和缓存自检；按需要移植 CoreMark，之后再验证 DDR 路线。

构建应使用 `make soc-rtl` 和 `make soc-app`。旧 `make rtl MODE=fpga` 复位地址为
`0x1bfffffc`；旧 hello/CoreMark 使用仿真 console/perf 地址，不能直接作为当前板端镜像。

本次仅核验并记录结论，没有修改 RTL、Tcl、软件或 CPU 子模块。
