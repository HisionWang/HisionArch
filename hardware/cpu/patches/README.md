# miniXiangShan 平台补丁

父仓库仍固定 miniXiangShan 提交 `0e6b521d8691d6660ff6e859782e649e1cd32a51`。
`make deps` 在该版本上应用本目录的补丁；不移动子模块 HEAD。

## 0001：修复 uncached store 的 AXI 字节使能

`MemData.storeMask()` 返回 XLEN 位的逐 bit 掩码，供 cache 数据合并使用。
原 `MSHREntry` 将它直接连接到 8 位 WSTRB，发生截断。例如写入 GPIO 的
`sw` 应启用 4 个字节，原逻辑却将 `0x00000000ffffffff` 截为 `0xff`，正确值是
`0x0f`。`hision_mmio32` 拒绝该事务并返回 SLVERR，CPU 的 `bus_error` 随即置位。
因此 JTAG 下载和读回可以成功，但 CPU 启动后 LED 与 UART 都无法正常写入。

补丁保留 cache 使用的 `storeMask()`，另加 `storeStrobe()`，每个字节提取一位
使能，并让 uncached store 使用它。不要直接把 `storeMask()` 改成 8 位。

## 准备与检查

在仓库根目录运行：

```bash
make deps
bash scripts/deps.sh --check
make soc-rtl
```

`make deps` 只接受固定提交的干净源码或恰好应用此补丁后的源码。干净源码会被打补丁，
已有补丁不会重复应用；其他本地修改或未跟踪文件会被保留并报错。`--check` 和
`make soc-rtl` 只检查准备状态，不会代替 `make deps` 修改 CPU 源码。
应用后 `git status` 显示 CPU 子模块有本地修改是预期现象。提交父仓库时应包含本目录
补丁与准备脚本；不要仅更新 gitlink，也不要把未提交的子模块修改当作已经随父仓库保存。

## 验证与上板

回归测试位于
[`UncachedStoreStrobeSpec.scala`](../../soc/src/test/scala/hisionarch/soc/UncachedStoreStrobeSpec.scala)，
在根目录执行：

```bash
sbt --server -batch 'testOnly hisionarch.soc.UncachedStoreStrobeSpec'
```

测试覆盖 SB/SH/SW/SD 的所有自然对齐字节位置，检查 cache 合并掩码和数据仍然正确，
并检查实际 MSHR 发出的字节使能、数据和背压期间的保持行为。

2026-12-11 的启动验证使用 `make soc-rtl` 生成的真实 CPU RTL、FPGA RAM 行为模型，
以及简化的 DDR/MMIO 响应模型，加载同一份 767 字节的 `soc_demo.bin`：

```text
旧逻辑：GPIO addr=0x40010000 data=0x183c7e66 WSTRB=0xff -> SLVERR -> bus_error
新逻辑：GPIO addr=0x40010000 data=0x183c7e66 WSTRB=0x0f -> 写入成功
UART：HisionArch / miniXiangShan CPU SoC
UART：DDR boot via JTAG. UART echo ready; 4x8 LED heart blinks every 0.5 s.
```

新 RTL 在第 24946 个仿真周期完成两行输出，未触发 `bus_error`。
此验证不包含 Vivado 互连和 MIG 的完整模型，也不代表已完成实板验证。

重新生成 RTL 后，必须重新综合、实现、生成并配置 bitstream；单独重编软件无法修复。
原有 LED 程序 BIN 可以复用。GUI 操作及重新运行步骤见
[`fpga/STARTUP.md` 第 11.1 节](../../../fpga/STARTUP.md#111-修复-cpu-写使能后更新已有工程)。
