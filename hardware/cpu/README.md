# 自研 CPU 子项目

miniXiangShan 是作者独立维护的 CPU 项目，通过 Git submodule 接入：
[XiangShanLab/miniXiangShan](https://github.com/XiangShanLab/miniXiangShan)。
固定版本由父仓库的 gitlink 保存，`.gitmodules` 保存仓库地址。
固定版本已包含 uncached store 字节使能修复，`make deps` 检查版本与源码是否干净。

```bash
make deps
git submodule status
```

主仓库直接编译本目录 `miniXiangShan/src/main/scala/`，仿真器复用该版本的 C++
驱动和 NEMU 构建脚本。CPU 内部文档和测试由子模块维护。
HisionArch 的平台配置、适配与加速器实现放在 `hardware/`。

初始化、恢复固定版本和有意升级的步骤见
[CPU 子项目与依赖管理](../../docs/howto/dependencies.md)。

## Uncached store 字节使能修复

修复已提交到 miniXiangShan：
[`e0ce403`](https://github.com/XiangShanLab/miniXiangShan/commit/e0ce40305a420873233033e13fbd72cc17df91c2)。
HisionArch 直接固定包含修复的版本，已移除本地补丁及自动应用流程。

`MemData.storeMask()` 保留供 cache 合并使用的逐 bit 掩码；`storeStrobe()`
从每个字节提取一位使能，供 `MSHREntry` 的 uncached store 使用。例如 GPIO 的
32 位写入需要 `WSTRB=0x0f`，旧逻辑截断 bit 掩码得到 `0xff`，会触发 MMIO
适配器的 SLVERR 和 CPU 的 `bus_error`。

平台回归测试位于
[`UncachedStoreStrobeSpec.scala`](../soc/src/test/scala/hisionarch/soc/UncachedStoreStrobeSpec.scala)，
在仓库根目录运行：

```bash
sbt --server -batch 'testOnly hisionarch.soc.UncachedStoreStrobeSpec'
```

测试覆盖 SB/SH/SW/SD 的所有自然对齐位置、cache 掩码与数据合并，以及实际 MSHR
发出的字节使能、数据和背压期间的保持行为。更新 CPU 后需重新生成 RTL 和 bitstream，
步骤见 [FPGA 启动说明第 11.1 节](../../fpga/STARTUP.md#111-修复-cpu-写使能后更新已有工程)。
