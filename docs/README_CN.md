# ea-FRDT — 中文总览

> **状态（2026-10）：** 本仓库为纯 C23 实现——12 个 C 翻译单元，无 C++ 源码、无 C++ 运行时。旧 C++23 树归档于 `backup/`，不参与构建。构建方式、文件布局与库用法见根 `README.md`、`CHANGELOG.md`、`libeafrdt/README.md`。


> **平台说明：** 预编译二进制仅 Windows x86_64。CI 在 Ubuntu（GCC + Clang）与 Windows（MSYS2 clang64）三 job 构建并冒烟；**macOS/BSD/ARM Linux/RISC-V 从未测试过**，编译出问题欢迎提 PR。
>
> **编译器要求：** C23。GCC 13+ 或 Clang 16+；MSVC 在 configure 阶段被拒。CMake 3.20+。
>
> **Windows target 硬约束：** 所有头文件开头 `#if defined(_WIN32) && !defined(__MINGW32__) #error ...`，同时排斥 MSVC cl.exe **和** LLVM 官方 `x86_64-pc-windows-msvc` clang。Windows 上的受支持构建是 MSYS2 **clang64**（target `x86_64-w64-mingw32`，自带 lld、支持 thin LTO，产物更小）与 **ucrt64**（GCC）；两者都在 CI 矩阵里跑全套闸门。

**ea-FRDT**（Floating-point Rigorous Devil Test，面向硅片魔鬼高压硬件测试）是一个 C23 命令行工具：让一个浮点数一步步往上（或往下）走，直到溢出、下溢或撞到安全上限。共支持 17 种浮点格式，覆盖二进制与十进制，含自写位级仿真，以及多线程压测模式——可让每个 worker 独占一个核独立跑格式链。

这不是报 GFLOPS 的基准测试，而是行走工具：从一个值出发，按固定步长（乘系数、乘 `1+1 ULP`、加 `1 ULP`、减 `1 ULP`）逐步推进，每步打印结果（静默模式下不打实时行），直到格式再也表示不了这个数。目的是看清：一个格式在第几步、以什么十六进制位型、经过多少次运算后崩掉。

**构建取向：** 最小静态二进制优先——Windows release 产物约 600–800 KB（Clang `-Oz` + ThinLTO + `-static` + section GC + 符号剥离，零外部 DLL），空闲常驻内存约 500–750 KB。无 GUI、无第三方运行时、无遥测、无 GPU 路径。

## 文档索引（同目录）

### 中文

- [本 README](README_CN.md) — 项目概述、命令行参数、退出原因
- [参数完整参考](PARAMETERS_CN.md) — 每个命令行参数、默认值、取值范围，对照源码
- [技术实现](IMPLEMENTATION_CN.md) — 17 种格式、模块、并发模型、BID/DPD 路径
- [fw_u256 技术原理](UINT256_CN.md) — 自研大整数设计、schoolbook 乘法、div10 短除法
- [工作原理](WORKING_CN.md) — runner 和状态机如何工作
- [单线程模式](MODE_SINGLE_CN.md) — 逐格式走路、步进模式、起点
- [动态线程池模式](MODE_ALL_CN.md) — 动态格式任务队列、默认 `-j ALL`、绑核、每线程总汇
- [使用风险](RISKS_CN.md) — 散热、功耗、系统稳定性警告
- [测试行业遮羞布](TESTING_DISHONESTY_CN.md) — 为什么行业基准测试隐藏边界情况
- [指令集架构边界](ISA_BOUNDARIES_CN.md) — x86/ARM/RISC-V/MIPS/PowerPC/SPARC/GPU/Wasm 浮点支持
- [项目诞生记](ORIGIN_CN.md) — 项目如何长成 17 格式压测工具
- [FAQ](FAQ_CN.md) — 常见问题和边缘情况
- [基线](BASELINE_CN.md) — 参考步数与已知良好锚点
- [运算复杂度](COMPLEXITY_CN.md) — 17 种格式单步软件成本（FP32=1× 基准）；结构档位、渐近阶与循环内速率锚点

### English

- [README](README_EN.md) · [Parameters](PARAMETERS_EN.md) · [Implementation](IMPLEMENTATION_EN.md) · [UInt256](UINT256_EN.md) · [Working](WORKING_EN.md) · [Single mode](MODE_SINGLE_EN.md) · [Dynamic pool mode](MODE_ALL_EN.md) · [Risks](RISKS_EN.md) · [Testing dishonesty](TESTING_DISHONESTY_EN.md) · [ISA boundaries](ISA_BOUNDARIES_EN.md) · [Origin](ORIGIN_EN.md) · [FAQ](FAQ_EN.md) · [Baseline](BASELINE_EN.md) · [Complexity](COMPLEXITY_EN.md)

## 为什么要做这个东西

标准浮点基准（SPEC CPU、MLPerf、各家 math 库 benchmark）测的是良好输入下的吞吐，回答不了验证编译器、调试微架构、审计十进制金融管线时真正重要的问题：

- 从 `1.0` 乘 `1.02` 走到 `binary128` 溢出要多少步？
- 对 `decimal64` BID 反复加 `1 ULP`，系数进位在哪一位十进制边界翻折？
- 8 线程绑 8 核各跑完整格式链，操作系统还让不让你按 Ctrl+C？
- 自写 `fp8-e4m3` 从 normal 翻到 subnormal 再翻到 infinity，位型长什么样？

## 构建

### 依赖

- C23 编译器：GCC 13+ 或 Clang 16+；MSVC 故意不支持（`CMakeLists.txt` 见到 MSVC 直接 `FATAL_ERROR`）。
- CMake 3.20+（推荐），或直接手敲编译命令。
- Windows 下需要 `winmm`（高精度定时器 `timeBeginPeriod`）。
- 无第三方依赖：不需要 libquadmath、Boost、Eigen；代码都在 `include/` 与 `src/`。

### CMake

```bash
cmake -B build
cmake --build build -j
```

CMake 默认 `Release`、开启 `-Wall -Wextra`，可执行文件名为 `ea-FRDT`。同一次构建还会产出 `libeafrdt.dll`、`eafrdt-cli`、`test_capi` 与 `eafrdt-consumer`；`cmake --install` 进一步安装 DLL、`c_api.h`、`find_package(eafrdt)` 配置与 pkg-config 文件（详见 `libeafrdt/README.md`）。

### 直接编译

```bash
# Linux（需要 POSIX 线程库）
cc -std=c23 -O2 -Wall -Wextra -pthread -Iinclude \
    src/main.c src/fw_num.c src/fw_str.c src/fw_globals.c src/fw_bin.c \
    src/fw_dec.c src/fw_dpd.c src/fw_fmt.c src/fw_walk.c src/fw_dump.c \
    src/fw_cui.c src/fw_plat.c -o ea-FRDT

# Windows（MSYS2 clang64，推荐 release 参数）
C:\msys64\clang64\bin\clang.exe -std=c23 -Oz -flto=thin \
    -ffunction-sections -fdata-sections -Wl,--gc-sections -static \
    -Iinclude src/*.c -lwinmm -o ea-FRDT
```

clang64 用自带 compiler-rt/lld。整棵树没有 C++ 运行时，`-static-libstdc++` 无从谈起；单加 `-static` 即得自包含产物。`-Oz -flto=thin -ffunction-sections -fdata-sections -Wl,--gc-sections -static` 这条 release 链接已做回归验证，Windows 实测 120,832 字节（约 118 KB）。需要微架构定向时加 `-march=x86-64-v2`、`-march=x86-64-v3` 或 `-march=native`。

## 快速上手

```bash
# 位置参数 = 每步延迟毫秒(0=不限速)；f32、起点 1.0、×1.02
./ea-FRDT 0

# binary16，max-finite 起点，×0.5，递减到 0
./ea-FRDT 0 -m fp16 -a max-finite -k 0.5

# 最小非规格化起点（独立开关，与 -a 互斥）
./ea-FRDT 0 -m fp32 -s

# dec64 BID，10 秒超时，静默
./ea-FRDT 0 -m dec64 -t 10 -q

# 括号内追加 hex / 分组二进制位表示
./ea-FRDT 0 -m fp32 --bits hex
./ea-FRDT 0 -m fp4 --bits bin

# 单格式每步原始字节落盘：256 字节 schema v2 头（头+载荷双 CRC-32、显式长度/记录几何）+ 载荷
./ea-FRDT 0 -m f64 --dump walk.bin

# 默认 13 格式链，-j ALL（每格式全部逻辑核任务），动态线程池；-j 3 = 每格式 3 份任务（末项延续，默认强绑核）
./ea-FRDT 0 -m all -j 3
```

## 支持的格式

| 分组 | 格式 | 说明 |
|---|---|---|
| 二进制 | `f16`/`fp16` `f32`/`fp32` `f64`/`fp64` | IEEE binary16/32/64 用整数尾数运算推进（步进路径不含 FPU 指令）；只有起点值从 `double` 进入 |
| 自写位级 | `fp4` `fp6` `fp8-e4m3` `fp8-e5m2` `bf16` `tf32` | 软件仿真 sign/exponent/mantissa，参数化 E/M/bias |
| 纯软件 | `x87` `fp128` | 80 位 x87 与 128 位 binary128，整数仿真，无 libquadmath |
| 十进制 BID | `dec32` `dec64` `dec128` | IEEE 754-2008 二进制整数十进制；dec128 用自研 `fw_u256` |
| 十进制 DPD | `dpd32` `dpd64` `dpd128` | IEEE 754-2008 密集打包十进制；数字数组运算，启动跑真实 pack→unpack 自检 |

`-m all` 默认链为 **17 选 13**：排除 DPD32/DPD64/DPD128（纯软件十进制数组、无 FPU 加速）与 Dec128（BID，每步走自研 `fw_u256` 系数乘法，较慢）。需要时用 `--only dpd32,dpd64,dpd128,dec128` 显式加入，或单格式模式 `-m dpd64`、`-m dec128`。确认门仅在 `-m all` 出现、且仅在标准输入是终端时生效：纳入 DPD32/64/128 或 Dec128 时触发二级红色 `[!!!]`；一级黄色 `[!]` 用于其他情形（如倍率小于 `1e-10`）。10 秒内按 `y` 继续，其他键或超时打印 `cancelled` 并退出 1；单格式模式不弹此门，管道输入的脚本也不会被拦住。

## 命令行参数

### 位置参数

| 参数 | 含义 |
|---|---|
| `delay_ms` | 第一个位置实参：每步间隔毫秒；`0` = 不限速。**起点不是位置参数，用 `-a` 指定。** 单格式模式缺位置参数会打印帮助；`-m all` 默认延迟 10 ms。 |

### 起点

| 参数 | 含义 |
|---|---|
| `-a <x>` / `--start <x>` | 起点 `x`（默认 `1.0`）：数字、科学/工程计数法，或 `0x` 原始位型；负值走向 `-inf`。 |
| `-a min-normal` / `min` | 最小**正规格化**正数（兼容别名 `minnormal`/`normmin`）。 |
| `-a max-finite` / `max` | 最大有限正数（兼容别名 `maxfinite`/`infmax`）。 |
| `-s` / `--subnormal` | 最小非规格化正数；与 `-a` 互斥。 |

### 步进模式

| 参数 | 含义 |
|---|---|
| `-k <r>` / `--factor <r>` | 每步乘 `r`（默认 `1.02`）；`>1` 递增到 `+inf`，`0<r<1` 递减到 0；`0`/负数/NaN/Inf 拒绝。 |
| `-g x1.02` / `x102` | 乘系数（默认步进）。 |
| `-g mululp` | 每步乘 `1 + 1 ULP`。 |
| `-g addulp` | 尾数每步加 `1 ULP`。 |
| `-g subulp` | 尾数每步减 `1 ULP`（递减）。 |

### 显示与输出

| 参数 | 含义 |
|---|---|
| `-f eng`/`sci`/`full` | 显示记法；`eng` 默认。 |
| `-d <n>` / `--digits <n>` | sci/eng 小数位；默认 `6`，`-1` 完整，范围 `0..100`。 |
| `--bits hex`/`bin`/`off`（`--showbits`） | 括号内追加位表示；`bin` 按 sign/exponent/coefficient 空格分组；默认 `off`。 |
| `-q` / `--quiet` | 抑制各单格式引擎的实时行与结束行，结果仍写入 `RunResult`，退出前只留一行 `总计 <N> 步 · <退出原因> · 墙钟 <t>` 尾行；`--json` 不打印该尾行，`--dump`/`--dump-events` 隐式静默但保留它。 |
| `--json` | 每次运行输出一个机器可读 JSON；无 ANSI、无进度。 |
| `--dump <file>` | 仅单格式模式：256 字节 schema v2 头（`0x10` 头 CRC-32、`0x14` 载荷 CRC-32、`0x18` 载荷长度、`0x20` 记录数、`0x28` 记录宽度）+ offset `256..EOF` 记录；`dump_inspect.py` 复算双 CRC 与 `记录数×宽度=载荷字节数` 几何。`-m all` 仅产出 flags bit2=empty 空头部、不写记录。 |
| `--dump-endian little`/`big` | 记录字节序；`little` 默认；仅单格式 `--dump`，值写 `0x0A`。 |
| `--dump-packed` | 紧凑记录宽度（如 tf32=3 B）；默认自然宽度；仅单格式 `--dump`，宽度写 `0x28`。 |
| `--dump-raw` / `--dump-no-header` | `--dump` 裸流修饰（两别名等价）：省略 256B 头、偏移 0 直接写连续位流（无 u128 步数前缀、无 CRC/长度头）；仅单格式，宽度沿用 packed、字节序沿用 endian；`-m all` 不支持、放弃文件；无 magic，`dump_inspect.py` 不校验。 |
| `--compare <file>` | 只读基线比对：按格式定位最后一条 JSON 记录，比对确定性 steps 与退出原因；差异仅走 stderr `[compare] ... MISMATCH`，退出码不变；不改运行、不写锚点文件。 |
| `--dump-events <file>` | 单格式 JSONL 轨迹（`start`/`exit` 两行：reason/steps/value/elapsed_ms）；打开即静默；`-m all` 拒绝；默认关、不影响步数基线。 |
| `--lang zh`/`en` | 界面语言；默认 `zh`。 |

### 并发与控制

| 参数 | 含义 |
|---|---|
| `-m all` | 动态线程池模式：每格式默认 ALL（全部逻辑核）份任务，池大小 `min(任务总数, 逻辑核数)`；线程一次跑一个格式任务，跑完立即领取下一个，不等其他格式结束（无格式屏障）。stdout 是终端时实时块每线程一行（步数、当前格式、当前值、耗时、步率），全部结束后擦除并在原位置补表格；stdout 被重定向时实时块关闭，改为表头先打、结束后补行。 |
| `-j <spec>` / `--jobs <spec>` | 每个链格式的任务份数，按位置对应：缺省或 `all` = 全部逻辑核；`-j 4` = 每个格式 4 份（末项延续）；`-j 1,2,4` 依次指定；闭区间 `-j 1-4`（等价 `1,2,3,4`，可混写 `all,2`，项数不足末项延续）；空值、负值、倒序/残缺范围、尾部非法项退出 2；任务进入同一动态队列，默认强绑核：池线程 k 钉在 `(base+k) % 逻辑核数`，`base` 默认 0，`--pin <core>` 只改起点。 |
| `--thread-summary`（别名 `--threads-summary`/`--show-threads`/`--per-thread`） | 结束后输出每线程总汇（线程/核/任务数/步数/耗时/步率/末格式/末值）；`--json` 追加 `threads` 数组；仅 `-m all` 有效。 |
| `--sleep <v>`（别名 `--sleep-ms`/`--process-sleep`） | 任务间进程休眠：`system`/`auto`（默认）随系统；数值钳到 10~1000 ms；仅 `-m all` 有效，单格式传入 exit 2。 |
| `--only <formats>` / `--modes <formats>` | `-m all` 的格式子集；重复名称/别名去重，避免同一格式重复计入；空值、尾随逗号、未知格式退出 2。 |
| `-t <s>` / `--timeout <s>` | 超时秒数；`0` = 直到终止（默认）。 |
| `-l <n>` / `--loop <n>` | `1` 默认（`0` 归 1），`-1` 无限，`>1` 重复（上限 1,000,000）。 |
| `-r <ms>` / `--refresh <ms>` | 监视器刷新间隔；默认 `0`（每步），`-m all` 默认 `1000` ms。 |
| `--steps <n>` | 固定跑满 N 步即终止（JSON token `fixed`、终端与尾行文案 `fixed-steps`；默认 `0`=关，与墙钟 `-t` 互补）；17 个格式一致生效，含 DPD×3；非法值 exit 2，默认行为不变。 |
| `--self-test` | 进入压测前跑纯逻辑自检（CRC-32/DPD 往返/BID 位宽元数据/hex 解析/净化），打印 `CHECKS=n FAILS=n` 后退出。 |
| `--pin <core>` | 绑定线程到逻辑核。单格式：绑本线程（默认不绑）；`-m all`：**默认强绑核**，池线程 k 用 `(core+k) % 逻辑核数`，不传起点即 0，`--pin <core>` 只改起点。越界或负值 exit 2；绑不上降级为不绑（实时块核号带 `*`）；退出自动复位亲和。 |
| `--boost` | 仅单格式：提升线程优先级（默认关、不提级）；`-m all` 拒绝（exit 2），退出复位；无提级能力平台为 no-op。 |
| `--priority <level>`（别名 `--prio` / `--process-priority`） | 进程级优先级，默认 `normal`（不传不改动继承值）；等级 `low` / `below-normal` / `normal` / `above-normal` / `high` / `realtime`（大小写不敏感，另接受 `idle` / `below` / `above` / `rt` 别名）。Windows 映射进程优先级类，POSIX 映射 nice 19/10/0/-5/-10，realtime 用 `SCHED_RR` priority 1；单格式、`-m all`、`--pairwise`、`--probe` 均生效。`high` / `realtime` 在 stderr 打红色 `[!!!]` 警告（可能导致系统不稳定/无响应）；平台拒绝时黄色告警后继续；未知/缺值 exit 2。 |
| `--max-seconds <s>` | 独立于 `-t` 的墙钟硬上限（默认 `0`=关）；到点仍记 `timeout`（不新增退出原因）；非法值 exit 2。 |
| `--preset iron` / `--iron` | 仅单格式：开启提级，未给 `--max-seconds` 时默认 60s 墙钟上限；不自动绑核、不读温度、不自动降频，仅 stderr 打 `[iron]` 说明；`-m all` 拒绝（exit 2）。 |
| `--pairwise <A,B>` / `--crosscheck` | 独立同起点对照（白名单 `dec32,dpd32` / `dec64,dpd64` / `f32,tf32`），按 steps/reason 输出 `MATCH`/`DIFF`；与遍历/并发/dump/调度开关互斥（exit 2）。 |
| `--sample-window <ms>` | 仅静默/JSON：按墙钟窗统计 steps/s 的 `min/avg/p95/max`；默认关，关闭时默认 JSON 不出现 `throughput` 块。 |
| `--probe boundaries` | 独立固定 32 步批量表：8 个快格式 × 4 类起点 = 32 格；不跑自然终止链、不改 17 格式步数基线；与多项开关互斥（exit 2）。 |

### 安全保护

以下无效输入硬退出（`2`，stderr 报错）：倍率为 0/负/非有限、起点无法解析、未知格式/开关、`--loop` 越界、畸形 `0x` 位串、特殊起点互相冲突、缺少位置参数 `delay_ms`（一行提示，不再重打帮助页；被拒的运行不产出 JSON 记录）。非致命警告在 `-m all` 汇总确认（一级黄色 `[!]`、二级红色 `[!!!]`；10 秒内按 `y`，否则 `cancelled`、退出码 `1`）：`-l -1` 配 `-t 0`（一级，警告而非拒绝）、`-k < 1e-10`（一级）、纳入 DPD×3 与 Dec128（二级）；单格式把这些警告直接打到 stderr，不做交互确认。错误信息中的用户字符串经 sanitize 过滤（剥离 ANSI 转义与 C0 控制字符），防终端注入。

## 退出原因

驱动记录七种枚举原因，打印/JSON 文案为：

- `overflow->inf`；`underflow->0`；`identity->stop`（无进展）；`safety->limit`（撞到 `2^120` 步数计数器）；`timeout`；`nan->nan`（第一个判定，有限起点不可达）；`fixed-steps`（仅 `--steps <n>` 触发的固定步数退出；JSON token 为 `fixed`）。

外层控制文案（非枚举原因）：`cancelled`（DPD/dec128 确认被拒或超时，退出码 `1`）。Ctrl+C 不走文案：SIGINT 处理函数先恢复控制台状态再 `_Exit(130)`，不打印汇总。

## 已知妥协

- 全树不用 `__int128`：步数计数器与 x87/fp128 的 112×112 尾数中间积都走 `src/fw_num.c` 里自研的 u128/u256（32 位分肢乘法，纯 64 位字）；dec128(BID) 系数是 34 位十进制字符串加自研 u256 打包；x87 存为单个 64 位尾数字加小整数指数，不用 `long double`。
- 默认 `-m all` 链为 17 选 13，DPD×3 与 Dec128 需 `--only` 显式开启。
- 不支持 MSVC；无 GPU offload；尚无 WebAssembly 目标。步进路径不含任何浮点运算：连同 f16/f32/f64 在内，所有格式都用整数尾数运算推进。

## 架构（模块化布局）

```
include/
  fw.h                 枚举、u128/u256 步数计数器、fw_val 标签联合、fw_result、全局量
  fw_fmt.h             格式注册表行、各家族原型、fw_walk_format
  fw_str.h             字符串构造器、位串、数字格式化、解析
  fw_dump.h            schema v2 落盘层 API
  fw_cui.h             唯一表现层（颜色、分位、表格、标签）
  fw_plat.h            OS 抽象：绑核、定时器、核数、线程
src/
  fw_internal.h        跨模块内部声明
  fw_num.c             自研 u128 / u256（无 __int128、无编译器大整数）
  fw_str.c             字符串构造器、位串、渲染、解析
  fw_globals.c         全局量、双语字符串、吞吐采样
  fw_bin.c             FK_BIN / FK_X87 / FK_Q128：二进制、x87、binary128 引擎
  fw_dec.c             FK_DEC / FK_BIGDEC：decimal32/64（uint64 系数）与 decimal128（十进制数字串）
  fw_dpd.c             DPD 十进制数字 + dpd_encode3/decode3 表
  fw_fmt.c             格式注册表、家族分发、共享渲染、记录打包
  fw_walk.c            17 种格式共用的单一推进驱动
  fw_dump.c            dump v2 写入 + CRC32
  fw_cui.c             终端表现层
  fw_plat.c            Win32 / POSIX 平台层 + worker 线程
  main.c               argv 解析、分发、JSON、自检、probe、pairwise
libeafrdt/             C ABI（c_api.c/h）、DLL 宿主（cli_main.c）、C ABI 验收（test_capi.c）
examples/              外部消费者示例（consumer.c + 独立 CMake 工程）
cmake/                 eafrdtConfig.cmake.in、eafrdt.pc.in
tests/                 run_tests.ps1（8 步）+ verify_endian.py / verify_raw.py /
                       verify_cli_contract.ps1 / verify_parity.ps1 / oracle_fp128.py / oracle_dec128.py
dump_inspect.py        schema v2 校验器：头/载荷双 CRC-32、长度与记录几何对账，带退出码与旧版容错
```

关键设计：一个 `fw_val` 标签联合（`kind`/`sign`/`inf`/`exp`/`man`/`lo`/`coeff[40]`/`digits[34]`）承载全部格式，热路径按 `kind` 走 `switch`，每步没有函数指针；参数按值拷贝给每个 worker；worker 槽位按缓存行对齐以消除伪共享；`SetThreadAffinityMask`/`pthread_setaffinity_np` 绑核、失败则降级不绑；不依赖 `long double`/`__float128`/libquadmath，也不依赖 `__int128`（u128/u256 自研在 `fw_num.c`）；DPD 系数是固定 `uint8_t digits[34]` 十进制数组，启动执行真实 pack→unpack 往返自检。

## 输出样例

单模式非静默（`ea-FRDT 0 -m dec32 --steps 3 --showbits hex`，ANSI 色已剥离）：

```
ea-FRDT 1.0.7 · C23 integer core
Clang 23.1.3 · Intel(R) Core(TM) i7-6700 CPU @ 3.40GHz
8 逻辑 / 4 物理线程 · 高精度计时器
--------------------------------------------------------------------------

▌ 引擎 / engine ────────────────────────────
  format         Dec32[BID] (dec32) · FK_DEC · 4 B/step
  layout         1 + 5 + 6 + 20 bits · BID
  range          max 9.999999e+96 · min 1.000000e-101
  precision      7 decimal digits · emax 96 · bias 101
  start          default · 1.000000e+0 · 0x25F00000
  factor         1.020000e+0 (step multiplied, raw double 1.02)
  limits         timeout 0 s · refresh 每步刷新 · delay 0.000 ms

[               0/3] Dec32[BID] = 1.000000e+0      0.000 ms           - steps/s    0%  0x25F00000
[               1/3] Dec32[BID] = 1.020000e+0      0.037 ms      26.8 K steps/s   33%  0x25F04E20
[               2/3] Dec32[BID] = 1.040400e+0      0.298 ms       6.7 K steps/s   67%  0x25F09DD0
[               3/3] Dec32[BID] = 1.061208e+0      0.351 ms       8.5 K steps/s  100%  0x25F0EF18

▌ 结果 / summary ────────────────────────────
  steps          3
  reason         fixed-steps
  final          1.061208e+0  （达到 --steps 上限）
  wall           0.351 ms · 8.5 K steps/s
总计 3 步 · fixed-steps · 墙钟 0.351 ms
```

实时行的方括号只在 `--steps` 给出固定预算时显示 `已走/总量`，否则只显示步数；`--showbits hex|bin` 才追加位串。结束卡片的 `throughput` 行仅在 `--sample-window` 时出现，`dump` 行仅在 `--dump` 时出现。

`-q`/`--json`/`--dump`/`--dump-events` 回到旧的极简形态：只留 `总计` 尾行（`--json` 连尾行都不打印）。逐格式模式表头为 `format / engine / steps / elapsed_ms / steps/s / reason / final_value`，带 `total` 合计行与墙钟+总吞吐脚注。

单格式无论是否 `-q`，都在退出前打出这一行 `总计` 尾行（`--json` 不打印，机器输出独占 stdout；`--dump`/`--dump-events` 隐式静默但保留尾行）；`-m all` 不打印该尾行，仍以汇总表收尾。

## 逐格式模式的风险

绑核 worker 可能挤占系统调度（小机器少绑核）；持续 100% 负载会触发热降频；纳入的 DPD worker 满载更久；`-l -1` 务必配 `-t`；本工具面向测试机，不建议在生产主机运行。
