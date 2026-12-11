# CPU 子项目与依赖管理

miniXiangShan 是独立维护的自研 CPU，位于 `hardware/cpu/miniXiangShan`。
Git submodule 用于分别维护 CPU 与系统平台的版本，并固定实验所用的 CPU 提交。

## 初始化

```bash
git submodule update --init --recursive
make deps
```

CPU 地址保存在 `.gitmodules`，固定提交保存在父仓库 gitlink。
`make deps` 初始化缺失的 CPU，检查工作区版本与 gitlink 一致，并应用
[uncached store 字节使能补丁](../../hardware/cpu/patches/README.md)。脚本只接受固定版本
的干净源码，或恰好应用此补丁后的源码；其他本地改动会被保留并报错。
因此准备完成后，CPU 子模块显示有本地修改是预期现象。

`bash scripts/deps.sh --check` 只检查，不应用补丁。`make soc-rtl` 使用这一检查模式，
缺少依赖或补丁时提示单独执行 `make deps`，不代跑准备阶段。

NEMU、CoreMark、NutShell 按各自锁文件进入被忽略的 `.deps/` 缓存。
`make clean` 保留依赖与源配置；删除缓存需要单独执行明确的维护操作。

## 恢复父仓库固定版本

先保存对子模块的本地修改，再执行：

```bash
git submodule update --init --recursive -- hardware/cpu/miniXiangShan
make deps
```

## 有意升级 CPU

以下命令在 HisionArch 根目录执行，切换到 CPU 仓库的 `master` 最新提交：

先保存自己的工作，再检查当前源码是否仅包含平台补丁；检查通过后才撤销这份已保存
在父仓库中的补丁，以便切换 CPU 版本：

```bash
bash scripts/deps.sh --check
# 仅在上一步成功时执行；如报未知改动，先保存和处理这些改动。
git -C hardware/cpu/miniXiangShan apply --reverse ../patches/0001-fix-uncached-store-strobe.patch
```

```bash
git -C hardware/cpu/miniXiangShan fetch origin
git -C hardware/cpu/miniXiangShan log --oneline HEAD..origin/master
git -C hardware/cpu/miniXiangShan checkout --detach origin/master
git -C hardware/cpu/miniXiangShan submodule update --init --recursive
git add hardware/cpu/miniXiangShan
make deps
make emu
```

要固定某个版本，将 `origin/master` 替换为选定的提交号或标签。
`git add` 要在 `make deps` 前执行：检查脚本以父仓库暂存区记录的 gitlink 为准。
随后将 CPU 版本更新作为主仓库变更提交保存。

升级时还需核对补丁是否适用于新提交：若上下文变化，应重制并验证补丁；若上游已经
包含修复，应同时调整 `scripts/deps.sh` 的补丁检查及构建记录。不要为了通过检查而
丢弃未知本地改动，也不要假定新版本仍需要同一补丁。

父仓库 gitlink 更新后，检查接口、差分 ABI 和内存属性变化，再重建平台并根据
升级范围验证。升级前后的实验使用不同版本记录。
日常运行按固定提交进行，避免把分支最新状态作为隐含实验输入。

## 继续开发自研 CPU

CPU 内部修改在 miniXiangShan 仓库中使用开发分支维护。CPU 修改形成提交后，
在 HisionArch 根目录执行 `git add hardware/cpu/miniXiangShan`，再构建平台并
记录新的 CPU 提交。平台和加速器实现继续在各自目录维护。
