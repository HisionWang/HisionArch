# stories15M：miniXS FPGA 串口交互推理

本应用把 `study/llama2-learning` 中的 stories15M 移植到已跑通 `soc_demo` 的
miniXS FPGA SoC。板端完成 BPE 分词、整个 Transformer 和贪心选词，串口接收提示词并输出续写。
沿用现有 bitstream，无需修改 RTL。模型适合英文短故事续写，每次输入独立开始，不保留聊天历史。

## 下载一次，串口输入多次

交互版完整镜像位于 `build/llama2.bin`，约 **58.6 MiB**，包含程序、FP32 权重、
分词词表/分数/索引和 RoPE 表。将新镜像下载一次，后续更换提示词无需编译或重新下载。
旧版 BIN 不含运行时分词所需数据，不能继续用来启动交互版。

先打开 **9600 baud、8N1、无流控**的串口终端，关闭终端本地回显。
在 **Vivado Tcl Console** 中执行：

```tcl
cd /nfs/home/wanghao/myWork/HisionArch
source fpga/scripts/jtag.tcl
hision::debug::attach fpga/targets/xc7k325t-v2.1/target.tcl
hision::debug::wait_ddr
hision::debug::load_bin software/apps/llama2/build/llama2.bin
hision::debug::run
hision::debug::status
```

`load_bin` 会先停核。镜像很大，需等待下载及读回完成后再 RUN；加载的是应用
`llama2.bin`，原始 `stories15M.bin` 没有 CPU 启动代码。

接下来只在 **串口终端** 操作。看到 `llama>` 后输入提示词并按回车：

```text
llama> Once upon a time
Prompt: Once upon a time
Prompt tokens: 5 / total steps: 32
--- text ---
Once upon a time, there was a little girl named Lily. ...
--- done ---
Forward steps: 32
Cycles: ...
Elapsed ms (includes UART): ...

llama> One day, a little cat
```

开始时等待用户输入，不自动执行默认故事。空行会使用内置默认提示词 `Once upon a time`。
生成结束后返回 `llama>`；不需要按 RST、再次 RUN 或下载镜像。

## 输入、命令与取消

| 输入 | 行为 |
| --- | --- |
| 提示词 + Enter | 开始一次独立续写，英文提示词效果较好 |
| 空行 + Enter | 使用打包时设置的默认提示词 |
| `/steps 64` | 将后续请求的总前向步数设为 64 |
| `/steps` | 查看当前步数 |
| `/help` | 显示简短帮助 |
| Ctrl-C（字节 `0x03`） | 取消当前计算，清除编辑中和排队的输入，返回提示符 |
| Backspace / Delete | 删除当前尚未提交行的最后一个 UTF-8 字符 |
| Ctrl-U | 清空当前尚未提交行 |

CR、LF、CRLF 均可作为行结束符。每行最多 **512 个 UTF-8 字节**；分词后的输入还需
满足 `token_count < steps <= 256`，默认总步数为 32。总步数包含处理提示词，不是额外生成字数。
超长提示词会被拒绝，可用 `/steps N` 增加步数或缩短提示词。以 `/` 开头的行按命令解释。

**计算期间仍可输入**：新行会排队，最多 8 行，按输入顺序在当前生成结束后处理。
计算期间不回显输入，以免打断输出文本；轮到它时会打印 `Prompt: ...` 确认内容。
生成中输入的 `/steps N` 同样排队，对后续请求生效。想立即换提示词时，先发送 Ctrl-C，
等待取消提示，再输入新提示词。终端若把 Ctrl-C 用作本机快捷键，需用“发送十六进制”发送 `03`。

程序在矩阵计算、注意力、分词和 UART 发送等待期间轮询接收 FIFO，不需要 UART 中断接线。
超长行、队列满或 UART 硬件接收错误会明确报 `INPUT ERROR`，损坏行不会作为截断提示词执行；
结束该行后重新发送。没有硬件流控，持续大批量粘贴仍受有限队列限制，实板最坏接收延迟尚待测量。
UART 状态读取会清除接收错误标志，平台代码会保存这些标志，避免被发送轮询吞掉；依据
[AMD PG142](https://docs.amd.com/api/khub/documents/dB1MAeh~uLG7FE62a5_QbA/content)。

## LED 与运行速度

当前 miniXS 为 `rv64im_zicsr_zifencei` / `lp64`，没有 FPU。FP32 加减乘除由
`libgcc` 软件实现，25 MHz 下每个 token 都可能等待很久。此次优化是交互输入，
没有量化模型或增加硬件加速器，不能期待主机上的生成速度。

| 状态 | LED 显示（沿用 board.txt 编号） |
| --- | --- |
| 启动和模型检查 | LED1 亮 |
| 前向计算 | LED1–LED6 表示第 1–6 层，LED7 表示分类器 |
| token 进度 | LED25–LED32 显示当前位置加一的低 8 位，256 回绕为 0 |
| 完成或取消后等待输入 | 心形 |
| 模型包错误或 CPU 异常 | 全亮，串口打印错误及十进制 mcause/mepc/mtval |

运行中 `bus_error` 应为 0。按板级 RST 会复位 DDR 和 CPU，之后需重新下载镜像并 RUN。
普通换提示词不需要复位；每轮从位置 0 开始，KV cache 按本轮位置覆盖，不继承上轮内容。

## 独立打包与编译

已生成的交互镜像可直接下载。需要重建时，以下命令在 **Linux 终端、仓库根目录**执行：

```bash
cd /nfs/home/wanghao/myWork/HisionArch
# 地址定义不存在时单独运行：
make soc-config

# 仓库附带固定版本模型和词表；先验证文件校验值。
make -C software/apps/llama2 verify-assets

# 只打包模型、完整分词元数据、默认提示词和默认步数。
make -C software/apps/llama2 assets PROMPT='Once upon a time' STEPS=32

# 只编译程序并链接已有资源，不代跑 assets 或 Vivado。
make app APP=llama2 CROSS_COMPILE=riscv64-unknown-elf-
```

`PROMPT` 和 `STEPS` 现在只决定启动后的默认值，实际提示词和步数可在串口修改。
如果改变默认值，需要依次执行 `assets` 和 `image`；仅在编译命令上传这两个参数不会改变
已打包内容。实际资源配置见 `build/assets.json`。交互版资源格式为版本 2，旧版资源会被拒绝。

直接运行 `make -C software/apps/llama2 image CROSS_COMPILE=riscv64-unknown-elf-` 也可编译。
`make soc-app` 仍只编译 `soc_demo`。不要用 `make run APP=llama2`，该入口面向仿真控制台应用。

构建需要主机 C 编译器、Python 3 和含 RV64IM/LP64 libgcc 的 RISC-V 裸机 GCC。
不需要目标 newlib/libm 或操作系统；临时文件使用 `build/tmp/`。
模型权重和 tokenizer 随仓库保存在 `assets/`，新克隆无需联网即可构建。仓库内的
[`assets.lock.json`](assets.lock.json) 固定来源版本、文件大小和 SHA-256；
`verify-assets` 会核对二进制内容。`fetch-assets` 是恢复文件的可选入口，下载完成后也会
校验大小及 SHA-256 再安装。`assets`、`image` 和检查目标本身不联网；也可指定其他校验文件：

```bash
make -C software/apps/llama2 assets \
  MODEL=/模型路径/stories15M.bin TOKENIZER=/词表路径/tokenizer.bin
```

## 内存与数值

镜像从 `0x80000000` 启动，依次包含代码、只读模型资源、BSS 和 64 KiB 栈，
总 RAM 保留量约 62.3 MiB，远低于板上的 2 GiB。准确地址见 `build/llama2.memory.txt`。
KV cache 为 `2 × 6 × 256 × 288 × 4 = 3,538,944` 字节，BSS 不占下载空间。

固定支持 dim=288、hidden=768、6 层、6 头、32000 词表、256 上下文的原始 stories15M，
共享 Embedding/分类器权重。板端 BPE 保持上游 BOS、dummy prefix、UTF-8 byte fallback
和按分数合并规则；分词与输入队列均使用有界存储，不依赖 malloc。
RoPE 在主机按原 FP32 顺序预计算；sqrt 使用整数开方和舍入，exp 使用范围缩减多项式。

## 验证

以下检查都是显式入口，构建镜像不会自动运行它们：

```bash
make -C software/apps/llama2 host-check
make -C software/apps/llama2 console-check
make -C software/apps/llama2 qemu-check CROSS_COMPILE=riscv64-unknown-elf-
```

- `host-check`：运行时分词与原版逐 token 对拍，包括 UTF-8、长度边界和随机输入；
  默认 32 步全部 logits 对拍最大绝对误差约 `2.96e-5`，选词一致；验证取消及多轮 KV 复用。
- `console-check`：CRLF、退格/Ctrl-U、队列环回/满、长行丢弃、UART 数据丢失、Ctrl-C。
- `qemu-check`：在真实 RV64IM 软浮点程序计算期间发送下一提示词，对照两轮文本，
  验证取消后恢复、非法步数和 EOF。日志保存于 `build/qemu-interactive.log`。
- 最终 ELF 检查入口、DDR 边界和指令编码，确保没有 C/F/D/A/V 指令。

QEMU 替换了启动和 UART/LED 接口，不能代替 miniXS RTL、DDR/MIG、实板串口时序验证；
其中的 cycle 数不是 FPGA 性能。该交互版本还需在实板确认。

## 来源与许可

`vendor/run.c` 保留上游源码不作改动，供主机打包及对拍使用；MIT 许可见
[`vendor/LICENSE`](vendor/LICENSE)。板端 `llama.c` 由该实现适配而来。

- 源码：`karpathy/llama2.c`，提交 `350e04fe35433e6d2941dce5a1f53308f87058eb`。
- run.c SHA-256：`9c4f2d5c6ae01b71726d1cc37530d71e60bff0ec7cc012565f16a43c1ca658bd`。
- 模型：`karpathy/tinyllamas`，提交 `0bd21da7698eaf29a0d7de3992de8a46ef624add`。
- 模型 SHA-256：`cd590644d963867a2b6e5a1107f51fad663c41d79c149fbecbbb1f95fa81f49a`。
- tokenizer SHA-256：`50a52ef822ee9e83de5ce9d0be0a025a773d019437f58b5ff9dcafb063ece361`。

固定版本模型卡将模型标为 MIT，见
[上游模型卡](https://huggingface.co/karpathy/tinyllamas/blob/0bd21da7698eaf29a0d7de3992de8a46ef624add/README.md)。
资源来源、许可和校验值保存在随 Git 提交的 `assets.lock.json`；约 58 MiB 的 stories15M
模型与 tokenizer 也随应用一同提交，生成的 `build/` 镜像仍不加入 Git。新克隆先运行
`verify-assets`，再按 `assets` → `image` 重建。
