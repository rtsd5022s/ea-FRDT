# ea-FRDT 当前技术实现

> **状态（2026-10）：** 本仓库为纯 C23 实现——12 个 C 翻译单元，无 C++ 源码、无 C++ 运行时。旧 C++23 树归档于 `backup/`，不参与构建。构建方式、文件布局与库用法见根 `README.md`、`CHANGELOG.md`、`libeafrdt/README.md`。


## 项目定位

ea-FRDT（Extreme Architecture - Floating-point Rigorous Devil Test）是一个 C23 命令行浮点压测工具。它从一个浮点值出发反复步进（乘系数、乘相对 ULP、加绝对 ULP、减绝对 ULP），每步打印结果（`-q` 下静默），直到格式溢出到无穷、下溢到零、撞到 `2^120` 安全计数器、超时，或无进展而停止。工具不报告 GFLOPS，只回答一个问题：**这个格式在第几步、以什么位型、经过多少次运算后崩掉**。

当前支持 17 种浮点格式，覆盖整数位级仿真（fp4…tf32）、纯软件二进制扩展精度（x87、fp128）、IEEE 754-2008 十进制 BID 与十进制 DPD 四条路线；没有原生浮点档，步进全部是整数运算，`double` 只用于起点解析与结果渲染。并发模式（`-m all`）按链顺序逐个格式推进，每种格式起 `-j` 个 worker（默认 1 个）跑完整格式链，当前格式全部结束才轮到下一个；**默认强绑核**（每格式第 k 个 worker 钉在逻辑核 `(base+k) % 逻辑核数`，`base` 默认 0，`--pin <base>` 仅改起点）、不提优先级。

## 17 种格式清单

`-m all` 按固定枚举顺序遍历；默认链跳过序号 9、12、15、16（DPD32/64/128 与 Dec128），即 17 选 13，可用 `--only` 加入。

| 序号 | 格式 | 位宽 | 路线 | 说明 |
|---|---|---|---|---|
| 0 | FP4 (E2M1) | 4 | 自写位级 | 最小实验格式 |
| 1 | FP6 (E3M2) | 6 | 自写位级 | 同系列 |
| 2 | FP8 E4M3 | 8 | 自写位级 | OCP FP8 |
| 3 | FP8 E5M2 | 8 | 自写位级 | IEEE 8 位浮点 |
| 4 | FP16 | 16 | FK_BIN | binary16 的整数模拟 |
| 5 | BF16 | 16 | 自写位级 | Brain Float，8 位指数 |
| 6 | TF32 | 19 | 自写位级 | TensorFloat-32，8 指数 + 10 尾数 |
| 7 | FP32 | 32 | FK_BIN | binary32 的整数模拟 |
| 8 | Dec32[BID] | 32 | BID | IEEE 754 十进制 |
| 9 | DPD32 | 32 | DPD | IEEE 754 密集十进制 |
| 10 | FP64 | 64 | FK_BIN | binary64 的整数模拟 |
| 11 | Dec64[BID] | 64 | BID | IEEE 754 十进制 |
| 12 | DPD64 | 64 | DPD | IEEE 754 密集十进制 |
| 13 | x87 | 80 | 纯软件 | 80 位扩展精度，纯整数仿真 |
| 14 | FP128 | 128 | 纯软件 | binary128，112 位尾数，224 位中间乘积 |
| 15 | Dec128[BID] | 128 | FK_BIGDEC | 34 位十进制系数，打包用自研 u256 |
| 16 | DPD128 | 128 | DPD | IEEE 754 密集十进制 |

## 模块架构

代码模块化：`include/` 6 个公开头，`src/` 1 个内部头 + 11 个编译单元，库/示例/打包三棵树并列；每个引擎家族一个源文件，不存在按格式拆分的源文件。

```
include/
  fw.h              枚举（FmtId/StepMode/DispFmt/StartKind/ShowBits）、u128 步数计数器、
                    fw_val 标签联合、fw_result、全局超时状态
  fw_fmt.h          格式注册表行（id/name/token/alias/kind/bytes/E/M/bias/sig/emax/
                    dbias/exp_bits）、各家族原型、fw_walk_format
  fw_str.h          字符串构造器（fw_sb）、位串、数字格式化、parse_number
  fw_dump.h         schema v2 落盘层入口
  fw_cui.h          单一呈现层：分组数字、耗时/计数格式、表格边框、标签
  fw_plat.h         OS 抽象：绑核、高精度定时器、核心数、线程句柄
src/
  fw_internal.h     跨模块内部声明（u128/u256 辅助、引擎原型）
  fw_num.c          自研 u128/u256：32 位分肢乘法、移位、add_at、div10、bit_length、
                    十进制转换；不用 __int128、不用编译器大整数
  fw_str.c          字符串构造器、位串、渲染、解析
  fw_globals.c      全局量、双语字符串、吞吐采样
  fw_bin.c          FK_BIN（fp4…f64）、FK_X87、FK_Q128：bin_mul/x87_mul/q128_mul 及其打包
  fw_dec.c          FK_DEC（dec32/64，uint64 系数）与 FK_BIGDEC（dec128，34 位数字串）
  fw_dpd.c          FK_DPD：uint8_t digits[34]、dpd_encode3/decode3、pack/unpack 自检
  fw_fmt.c          注册表、家族分发、共享渲染、记录宽度与打包
  fw_walk.c         17 种格式共用的单一推进驱动
  fw_dump.c         v2 写入 + CRC32
  fw_cui.c          终端表现层
  fw_plat.c         Win32 / POSIX 平台层 + worker 线程
  main.c            main、参数解析（含 --pairwise/--probe）、单格式分发、
                    256 字节 schema v2 头、ALL 模式逐格式 worker 调度、JSON、自检
```

## 核心数据结构

**fw_u128 / fw_u256**：`uint64_t w[2]` / `w[4]`，小端字序。`fw_u128_mul64` 是 64×64→128 的 32 位分肢实现（不用 `__int128`）；`fw_u256_mul` 是 4×4 部分积的 schoolbook 循环，进位用两次显式回绕判断折叠；`fw_u256_mul128` 复用会逐字传播进位的 `u256_add_at`；另有 `fw_u256_shr/shl`、`fw_u256_div10`、`fw_u256_bit_length`、`fw_u256_to_dec`。

**dec32 / dec64（FK_DEC）**：系数放 `fw_val.man`（`uint64_t`）、指数放 `exp`；乘法保留精确 128 位积（`fw_u128_mul64`），在格式位数边界**只舍入一次**（半值取偶）。

**dec128（FK_BIGDEC）**：系数是 `fw_val.coeff[40]` 里的 NUL 结尾十进制串（至多 34 位），指数在 `fw_val.exp`。乘法是十进制串竖式乘法，随后在 34 位边界**单次**舍入并带 sticky 位（半值取偶）。打包把低 33 位转成 `u256`，输出 `符号 | combo5 | 指数延续 | 110 位系数`，并把补零位数从指数里扣掉，保证编码值与渲染值一致。

**DPD（FK_DPD）**：系数是 `uint8_t digits[34]` + `nd`，MSD 在前；乘法逐位加进位。打包经 `dpd_encode3/decode3` 表把每个十进制三元组编成 10 位，启动执行真实 pack→unpack 往返自检（`[DPD-SELFCHECK] OK`；stderr 出现 `MISMATCH` 即往返失败）。

**FK_BIN / FK_X87 / FK_Q128**：注册表行提供 `E`/`M`/`bias`；`bin_from_double`/`bin_mul`/`bin_ulp` 在符号/指数/尾数整数上工作，显式处理溢出/下溢/规范化/次正规。`q128_mul` 用 `fw_u256_mul` 得到精确 224 位积后单次舍入（guard + sticky、半值取偶）；`x87_mul` 与 `q128_mul` 都不使用 `long double`。

**ALL 模式 worker 状态**：每个 worker 一份参数块与一份结果块，启动时按值拷贝；worker 只写自己的块，主线程对当前格式 join 后统一读取（随后才启动下一个格式），因此无锁、无共享可变计数器。

## 步进模式

| 模式 | 参数 | 行为 |
|---|---|---|
| x1.02（默认） | `-k 1.02` / `-g x1.02` | 每步乘 `factor`；`<1` 递减；0/负/非有限拒绝 |
| 相对 ULP | `-g mululp` | 每步乘 `1 + 1 ULP` |
| 绝对 ULP 加 | `-g addulp` | 尾数每步加 `1 ULP` |
| 绝对 ULP 减 | `-g subulp` | 尾数每步减 `1 ULP`（递减） |

## 起点

| 起点 | 参数 | 说明 |
|---|---|---|
| 默认 | 无 | 从 `1.0` 起 |
| 数值/原始位型 | `-a <x>` | 数字、科学/工程计数法或 `0x` 位型；负值走向 `-inf`；NaN/Inf 拒绝 |
| 最小正规格数 | `-a min-normal`（`min`） | 最小**正规格化**正数 |
| 最大有限数 | `-a max-finite`（`max`） | 最大有限正数 |
| 最小非规格数 | `-s` / `--subnormal` | 最小非规格化正数；与 `-a` 互斥 |

第一个位置参数是 `delay_ms`（调速），不是起点。

## 动态线程池并发模型

`-m all` 下：

1. 解析 `--only`；否则构建默认 13 格式链（跳过 DPD32/64/128 与 Dec128）。
2. 汇总警告；链含 DPD 或 Dec128 时打印二级红色 `[!!!]` 确认，最多等 10 秒按 `y`；其他键/超时返回 `cancelled`。该统一确认在 `-m all` 中执行。
3. 打印 CPU 型号（CPUID leaf `0x80000002–4`）、逻辑核心数；物理核心 Windows 用 `GetLogicalProcessorInformation`，Linux 返回 `0`（跳过显示）。
4. 按 `-j` 为每个格式设任务份数（缺省 `ALL` = 逻辑核数，`all` token 可混写；非正归 1，超过逻辑核数截断；空值/非法项 exit 2）。总任务 `T = sum(per)`，池大小 `P = min(T, 逻辑核数)`；池线程 k 绑核 `(base+k) % 逻辑核数`，`base` 默认 0（即默认强绑核），`--pin <base>` 只改起点（Windows `SetThreadAffinityMask`，Linux `pthread_setaffinity_np`，失败降级为不绑）。`--boost`/`--preset iron` 在本模式仍拒绝。
5. 调度是**动态任务队列、无格式屏障**：构造 format-major 任务数组（每个任务是一份完整单线程 walk，带独立 `fw_result`/`fw_progress`），启动 `P` 个池线程，各自循环 `atomic_fetch_add(&next_task, 1)` 领取；线程跑完当前任务立刻领取下一个，可跨格式，绝不会等其他格式或线程结束。队列还有任务且 `--sleep` 非 0 时，线程按设定毫秒休眠。
6. 段头、列头与「动态线程池 / 无格式屏障」提示在起线程**之前**打印；实时块首行 `-- 线程池 P worker · X/T 完成 · 动态领取格式，无格式屏障`，随后每个池线程一行 `[步数] 格式 wK/P cXX = 值 耗时 steps/s`（空闲线程格式显示 `--`），按终端高度裁剪（预留 7 行），`stdout` 不是终端时整块关闭。
7. 全部任务结束后擦除实时块，原位补打汇总表：每格式一行（合并该格式所有任务：步数、耗时、步率、退出原因、终值）+ `total` 合计行 + 墙钟脚注；`--thread-summary` 追加每线程总汇（线程/核/任务数/步数/耗时/步率/末格式/末值）。
8. 时间显示逐层 Y/M/D/H/M/S/ms，时长增长时各层都渲染。10. loop 显示：`-l 1` 省略 `loop=`；`-l N` 显示 `loop=当前/总数`；`-l -1` 显示 `loop=当前`。

## BID 路线

BID（Binary Integer Decimal）把十进制系数存为二进制整数：dec32/64 用 `uint64_t`，dec128 用自研 `u256`。布局遵循 IEEE 754-2008：1 位符号、组合字段、指数延续位 + 系数；组合字段高位编码 NaN/无穷/有限。乘 1.02 = 系数 ×102、指数 −2；规范化时系数越界则除以 10、指数加 1。dec128 的舍入只在 34 位边界发生一次（sticky 位 + 半值取偶），且指数字段随补零同步下调，保证载荷与渲染值不打架。

## DPD 路线

DPD（Densely Packed Decimal）把 3 个十进制数字编成 10 位二进制，与 BID 完全独立：系数为 `uint8_t digits[34]`、逐位乘法。DPD32/64/128 默认不在 `-m all` 链内（纯软件、无硬件十进制 FPU，约慢 20–30 倍）；纳入时触发二级红色确认。declet 表与打包/往返自检都在 `src/fw_dpd.c`。

## 纯软件二进制格式

**x87**（80 位）：1 符号、15 指数、64 尾数（含 1 位显式前导）；纯整数仿真，不用 `long double`。

**FP128**（128 位）：1 符号、15 指数、112 尾数；纯整数仿真、224 位中间乘积；不依赖 `__float128` 或 libquadmath。

二者用于摆脱编译器扩展依赖：GCC `long double` 在 x86-64 上为 80 位、ARM 上为 128 位，libquadmath 为 GCC 专有；纯软件保证跨 GNU 目标行为一致。

## 安全防护

无效输入才硬退出（`2`，stderr）：倍率为 0/负/非有限、起点无法解析、未知格式/开关、`--loop` 超出 `-1..1000000`、畸形 `0x` 位串、特殊起点冲突。

非致命警告在 `-m all` 汇总确认（一级黄色 `[!]`、二级红色 `[!!!]`，10 秒 `y` 门）：

- `-l -1` 配 `-t 0`：一级警告（可能满载 CPU），是警告而非拒绝。
- `-k < 1e-10`：一级警告（所需步数可能极大）。
- 纳入 DPD×3 / Dec128：二级红色确认。

步数计数器是 `fw_u128`（两个 `uint64_t` 字，自研进位加法，不用 `__int128`）；驱动安全上限 `2^120`，常规运行不可达。Ctrl+C 由处理函数 `fw_teardown_on_exit(); _Exit(130)` 立即收尾，不打印汇总。

## 输出格式

- 工程计数法（默认）6 位尾数；`-f sci`、`-f full`；`-d`/`--digits` 控制小数位（`-1` 完整，范围 `0..100`）。
- `--bits hex|bin|off`（`--showbits`）在括号内附位型；`bin` 按 sign/exponent/coefficient 分组。
- `--json` 输出一个机器可读对象（隐式静默）；`--dump <file>` 仅对单格式模式生效：写 256 字节 schema v2 固定头 + 逐步记录，头自身带 CRC-32、载荷带 CRC-32，并显式记录载荷字节数与记录几何，用 `python dump_inspect.py <file>` 做头/载荷双 CRC 与长度对账。`-m all` 为逐格式遍历、各格式记录宽度不一，不序列化记录，只写出 flags bit2=empty 的空头部。
- `--lang zh|en` 双语界面（默认 `zh`）。
- 单格式运行退出前打一行 `总计 <N> 步 · <退出原因> · 墙钟 <t>` 尾行（`print_run_summary`，模板驱动与 DPD 手写循环共用）：`-q` 只留这行、`--dump`/`--dump-events` 隐式静默但保留、`--json` 不打印；`-m all` 不打印，仍以汇总表收尾。

## dump 文件格式（schema v2，固定 256 字节，多字节整数一律小端）

记录紧随头部（偏移 `256 .. EOF`）。下表为头部布局；`dump_inspect.py` 按此复算头部 CRC、载荷 CRC 与记录几何。

| 偏移 | 类型 | 字段 | 说明 |
|---|---|---|---|
| 0x00 | char[8] | magic | `"EAFRDT2\0"` |
| 0x08 | u8 | schema_version | 固定 2；0x09 保留为 0 |
| 0x0A | u8 | payload_endian | 0=小端（x86 原生），1=大端 |
| 0x0B | u8 | packed | 0=自然宽度，1=紧凑（如 tf32=3B 而非 4B） |
| 0x0C | u32 | flags | bit2(0x4)=empty（无记录，如 `-m all` 或被中止运行） |
| 0x10 | u32 | header_crc32 | IEEE 802.3 反射多项式；计算该值时本 4 字节槽保持 0 |
| 0x14 | u32 | payload_crc32 | 覆盖区间 `[256, 256+payload_bytes)`，与 Python `binascii.crc32` 兼容 |
| 0x18 | u64 | payload_bytes | 权威载荷字节数 |
| 0x20 | u64 | record_count | record_size>0 时等于 payload_bytes/record_size |
| 0x28 | u32 | record_size | 权威每记录字节数；packed 下取实际紧凑宽度 |
| 0x2C | u8 | format_id | 0..16，对应下方格式表 |
| 0x2D | u8 | step_mode | 0=x1.02，1=mululp，2=addulp，3=subulp |
| 0x2E | u8 | start_kind | 0=数值默认，1=subnormal，2=min-normal，3=max-finite |
| 0x2F | u8 | reason | 0 overflow，1 underflow，2 identity，3 safety，4 timeout，5 nan，6 fixed（`--steps` 截断），0xFF=unknown/未运行 |
| 0x30 | f64 | start_value | IEEE binary64 起点数值 |
| 0x38 | f64 | factor | IEEE binary64 倍率 |
| 0x40 | i64 | timestamp_unix_s | Unix 秒（UTC） |
| 0x48 | u64 | elapsed_us | 本次运行墙钟微秒 |
| 0x50 | u32 | timeout_sec | 超时上限（秒，0=不限） |
| 0x54 | i32 | loop_count | 重复次数（-1=无限） |
| 0x58 | f64 | delay_ms | 每步限速毫秒 |
| 0x60 | char[32] | format_name | NUL 填充，最长 31 字符 |
| 0x80 | char[32] | tool_version | 如 `v1.0.7` |
| 0xA0..0xFF | bytes | reserved | 保留零填充 |

`dump_inspect.py` 退出码：`0`=头/载荷 CRC、文件长度与记录几何全部一致；`1`=文件可读但 CRC 不符，或文件长度、`record_count×record_size` 与载荷字节数不一致；`2`=非 v2（过短、magic 不符、旧 v1 遗留布局）；`3`=无法打开/解析异常。旧 v1 布局（`0xC0` DPD 倍率位串、`0xE0` 载荷 CRC、`0xE8` 自制 CPU hash）不再被该工具解析，旧样本会被判为不支持而非崩溃。

**裸流模式 `--dump-raw` / `--dump-no-header`（`--dump` 的修饰符，两别名等价）**：省略上述 256 字节头——不预留、不写头、不算 CRC、不做长度对齐；文件从偏移 0 直接追加连续原始位流。流中不写 u128 步数前缀（步数仍只进入终端显示与 `--json`）。记录宽度仍由 `--dump-packed` 决定、字节序仍由 `--dump-endian` 决定。该模式仅单格式；`-m all` 因宽度交织不支持，会关闭并删除输出文件。裸流无 magic、无长度，`dump_inspect.py` 不识别（按退出码 2 判为非 v2），需外部按固定记录宽度或 hexdump 解析。

## 构建

```bash
# CMake（默认 Release、-Wall -Wextra、产物 ea-FRDT；CMake 3.20+）
cmake -B build
cmake --build build -j

# Linux 直接编译
# Linux 直接编译
cc -std=c23 -O2 -Wall -Wextra -pthread -Iinclude \
   src/main.c src/fw_num.c src/fw_str.c src/fw_globals.c src/fw_bin.c \
   src/fw_dec.c src/fw_dpd.c src/fw_fmt.c src/fw_walk.c src/fw_dump.c \
   src/fw_cui.c src/fw_plat.c -o ea-FRDT

# Windows MSYS2 clang64 release（推荐；thin LTO、段回收、静态）
C:\msys64\clang64\bin\clang.exe -std=c23 -Oz -flto=thin \
    -ffunction-sections -fdata-sections -Wl,--gc-sections -static \
    -Iinclude src/*.c -lwinmm -o ea-FRDT
```

要求 C23（GCC 13+ 或 Clang 16+）；`CMakeLists.txt` 遇到 MSVC 直接 `FATAL_ERROR`，所有公开头仍保留 `#if defined(_WIN32) && !defined(__MINGW32__) #error ...`，同时排斥 MSVC cl.exe 与 LLVM 官方 `x86_64-pc-windows-msvc` clang。无第三方依赖（无 libquadmath/Boost/Eigen），也无 C++ 运行时。CI（GitHub Actions）三个 job：Ubuntu GCC、Ubuntu Clang、Windows MSYS2 clang64（Ninja + `clang`，不碰 MSVC generator）；Linux 与 Windows 两个 job 还会把库装进临时 prefix、用 `find_package(eafrdt)` 构建 `examples/` 并运行消费者。未启用 `-Werror`，warning 不会导致任务失败。

## 已知局限

- `fw_u256` 只实现引擎用得上的操作（乘法、移位、add_at、div10、比较、十进制转换），没有通用 256 位除法。
- DPD declet 串联采用定长对称 pack/unpack 子单元 + 真实 pack→unpack 自检。
- 全树不用 `__int128`：步数计数器、x87/fp128 的 112×112 尾数积、dec128 的系数打包都走 `src/fw_num.c` 的自研 u128/u256。x87 存储为单个 64 位尾数字加小整数指数，不使用 `long double`。
- `eafrdt_walk` 内部串行化并发调用，同一进程内两次 walk 不会并行；CLI 的 ALL 模式用自己的逐格式 worker 调度，不走该 ABI。
- 不支持 MSVC、无 GPU offload、无 WebAssembly 目标。
- Linux 物理核心数返回 `0`（跳过显示）；Windows 用 `GetLogicalProcessorInformation`。
