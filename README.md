# ea-FRDT

[![CI](https://github.com/rtsd5022s/ea-FRDT/actions/workflows/ci.yml/badge.svg)](https://github.com/rtsd5022s/ea-FRDT/actions/workflows/ci.yml)
[![License: MIT](https://img.shields.io/badge/License-MIT-yellow.svg)](LICENSE)
[![C23](https://img.shields.io/badge/C-23-blue.svg)](CMakeLists.txt)

**ea-FRDT** (Floating-point Rigorous Devil Test) is a zero-dependency C23 command-line tool that walks 17 binary and decimal floating-point formats (IEEE 754 fp128, x87 80-bit, BID/DPD decimal) through ULP and overflow/underflow boundaries using pure-integer arithmetic.

## Demo

Real output from the v1.0.7 release binary (Clang 23.1.3, Intel i7-6700; timing varies by machine):

```text
$ ./ea-FRDT --lang en 0 -m f32 --steps 3

ea-FRDT 1.0.7 · C23 integer core
Clang 23.1.3 · Intel(R) Core(TM) i7-6700 CPU @ 3.40GHz
8 logical / 4 physical threads · high-resolution timer
--------------------------------------------------------------------------

▌ engine ────────────────────────────
  format         FP32 (f32) · binary · 4 B/step
  layout         1 + 8 + 23 bits · bias 127
  range          max 3.402823e+38 · min 1.401298e-45
  precision      24-bit significand · 7.22 decimal digits
  start          default 1.0 · 1.000000e0 · 0x3F800000
  factor         1.020000e0 (step multiply factor, raw double 1.02)
  limits         timeout 0 s · refresh every step · delay 0.000 ms

[               0/3] FP32   = 1.000000e0      0.000 ms           - steps/s    0%
[               1/3] FP32   = 1.020000e0      0.036 ms      27.8 K steps/s   33%
[               2/3] FP32   = 1.040400e0      0.391 ms       5.1 K steps/s   67%
[               3/3] FP32   = 1.061208e0      0.983 ms       3.1 K steps/s  100%

▌ summary ────────────────────────────
  steps          3
  reason         fixed-steps
  final          1.061208e0  (step cap reached)
  wall           0.983 ms · 3.1 K steps/s
TOTAL 3 steps · fixed-steps · wall 0.983 ms
```

![ea-FRDT terminal demo — real output of --lang en 0 -m f32 --steps 3](assets/demo-terminal.svg)

Rendered terminal snapshot of the same output: [assets/demo-terminal.svg](assets/demo-terminal.svg).

## Quick start

```bash
# 1. One format, quiet, walk f32 from 1.0 until overflow/underflow
./ea-FRDT --lang en 0 -m f32 -q

# 2. Dynamic worker pool, two formats, per-thread summary after completion
./ea-FRDT --lang en 0 -m all --only f32,dec32 --steps 1000 -y --thread-summary

# 3. Full bilingual help and JSON output
./ea-FRDT --lang en -h
./ea-FRDT --lang en 0 -m dec64 --steps 5 --json
```

`--lang en` forces English display; use `--lang zh` for Chinese.

Prebuilt Windows and Linux static binaries are attached to [Releases](https://github.com/rtsd5022s/ea-FRDT/releases); build from source with CMake or the raw `cc` commands under [Build](#build).

## Supported formats

| Group | Formats | Notes |
|---|---|---|
| Binary (integer) | `f16`/`fp16` `f32`/`fp32` `f64`/`fp64` | IEEE binary16/32/64 stepped on an integer significand; only the start value enters as `double` |
| Bit-level (hand-rolled) | `fp4` `fp6` `fp8-e4m3` `fp8-e5m2` `bf16` `tf32` | Software simulation, parameterized E/M/bias |
| Pure software | `x87` `fp128` | 80-bit x87 extended and 128-bit binary128, pure integer arithmetic; no libquadmath |
| Decimal BID | `dec32` `dec64` `dec128` | IEEE 754-2008 binary integer decimal; dec128 uses hand-rolled `fw_u256` |
| Decimal DPD | `dpd32` `dpd64` `dpd128` | IEEE 754-2008 densely packed decimal; real pack→unpack self-check |

`-m all` runs a default chain of 13 of 17 formats (excludes DPD32/64/128 and dec128 — they are pure software and much slower). Add them explicitly with `--only dpd32,dpd64,dpd128,dec128`. The confirmation gate appears only in `-m all`: DPD/dec128 raises a red `[!!!]`; other cases (infinite loop without timeout, tiny factor) raise a yellow `[!]`. Press `y` within 10 s to continue; single-format mode skips the gate.

## Documentation

### English

- [Positioning](docs/POSITIONING_EN.md) — why ea-FRDT is "neither fish nor fowl": the empty niche between burn-in tools, benchmarks, tutorials, compiler tests, and codec libraries
- [README](docs/README_EN.md) — project overview, command-line flags, exit reasons
- [Parameter reference](docs/PARAMETERS_EN.md) — every CLI flag, default, valid range, verbatim from source
- [Implementation](docs/IMPLEMENTATION_EN.md) — full technical overview of all 17 formats, modules, concurrency model, BID/DPD paths
- [fw_u256 internals](docs/UINT256_EN.md) — hand-rolled big-integer design, schoolbook multiply, div10 short division
- [Working principles](docs/WORKING_EN.md) — how the runner and state machine work
- [Single-thread mode](docs/MODE_SINGLE_EN.md) — per-format walk, step modes, start values
- [Dynamic worker-pool mode](docs/MODE_ALL_EN.md) — dynamic format-task queue, `-j ALL` default, core pinning, per-thread summary
- [Risks](docs/RISKS_EN.md) — thermal, power, system-stability disclaimers
- [Testing dishonesty](docs/TESTING_DISHONESTY_EN.md) — why industry benchmarks hide edge cases
- [ISA boundaries](docs/ISA_BOUNDARIES_EN.md) — x86/ARM/RISC-V/MIPS/PowerPC/SPARC/GPU/Wasm float support
- [Origin story](docs/ORIGIN_EN.md) — how ea-FRDT grew from a 20-line script to a 17-format stress tool
- [FAQ](docs/FAQ_EN.md) — common questions and edge cases
- [Baseline](docs/BASELINE_EN.md) — reference step counts and known-good anchors
- [Complexity](docs/COMPLEXITY_EN.md) — per-step software cost of all 17 formats, FP32 = 1× baseline

### 中文

- [产品定位：四不像](docs/POSITIONING_CN.md) — 为什么 ea-FRDT 不属于烤机/基准/教学/编译器测试/编解码库任何一类，以及这个缝隙为什么空着
- [README](docs/README_CN.md) — 项目概述、命令行参数、退出原因
- [参数完整参考](docs/PARAMETERS_CN.md) — 每个命令行参数、默认值、取值范围，一滴不差对照源码
- [技术实现](docs/IMPLEMENTATION_CN.md) — 17 种格式、模块、并发模型、BID/DPD 路径完整技术概览
- [fw_u256 技术原理](docs/UINT256_CN.md) — 自研大整数设计、schoolbook 乘法、div10 短除法
- [工作原理](docs/WORKING_CN.md) — runner 和状态机如何工作
- [单线程模式](docs/MODE_SINGLE_CN.md) — 逐格式走路、步进模式、起点
- [动态线程池模式](docs/MODE_ALL_CN.md) — 动态格式任务队列、默认 `-j ALL`、绑核、每线程总汇
- [使用风险](docs/RISKS_CN.md) — 散热、功耗、系统稳定性警告
- [测试行业遮羞布](docs/TESTING_DISHONESTY_CN.md) — 为什么行业基准测试隐藏边界情况
- [指令集架构边界](docs/ISA_BOUNDARIES_CN.md) — x86/ARM/RISC-V/MIPS/PowerPC/SPARC/GPU/Wasm 浮点支持
- [项目诞生记](docs/ORIGIN_CN.md) — ea-FRDT 如何从二十行脚本长成 17 格式压测工具
- [FAQ](docs/FAQ_CN.md) — 常见问题和边缘情况
- [基线](docs/BASELINE_CN.md) — 参考步数与已知良好锚点
- [运算复杂度](docs/COMPLEXITY_CN.md) — 17 种格式单步软件成本（FP32=1× 基准）

## Why this exists

Standard floating-point benchmarks (SPEC CPU, MLPerf, vendor math-library benchmarks) measure throughput on realistic workloads with well-behaved inputs. They do not answer the engineering questions that actually matter when you are verifying a compiler, debugging a microarchitecture, or auditing a decimal finance pipeline:

- How many steps from `1.0` times `1.02` does it take to overflow `binary128`?
- When you add `1 ULP` repeatedly to a `decimal64` BID number, at which decimal boundary does the coefficient carry wrap?
- If you pin 8 threads to 8 cores and run the full format chain on each, does the OS scheduler still let you press Ctrl+C?
- What does the bit pattern look like when a hand-rolled `fp8-e4m3` simulation flips from normal to subnormal to infinity?

ea-FRDT exists to answer those questions directly, without a library in between.

## Build

### Requirements

- A C23 compiler: **GCC 13+ or Clang 16+**. MSVC is not supported and is intentionally excluded (CMake aborts if it sees MSVC).
- CMake 3.20+ (recommended) or a raw compiler invocation.
- On Windows: `winmm` library for high-resolution timer (`timeBeginPeriod`).
- No external dependencies. No libquadmath. No C++ runtime. Everything lives in `include/` and `src/`.

### CMake

```bash
cmake -B build -DCMAKE_C_STANDARD=23
cmake --build build -j
```

`CMakeLists.txt` declares `project(ea_FRDT LANGUAGES C)` — only C is enabled, so a C++ compiler is never invoked. CMake produces the standalone `ea-FRDT` executable. With `-DEAFRDT_BUILD_SHARED=ON` (the default) it also produces `libeafrdt.dll`, the DLL-linked `eafrdt-cli` host, the `test_capi` C-ABI acceptance program and the `eafrdt-consumer` example.

### Install and consume the library

```bash
cmake -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Release
cmake --build build
cmake --install build --prefix /path/to/prefix
```

Installed layout: `include/c_api.h`, `lib/liblibeafrdt.dll.a` + `bin/libeafrdt.dll`, `lib/cmake/eafrdt/*.cmake`, `lib/pkgconfig/eafrdt.pc`, plus the `ea-FRDT`, `eafrdt-cli` and `eafrdt-consumer` executables in `bin/`. On Linux/macOS the same install yields `lib/libeafrdt.so*` instead of the DLL pair; `find_package` and `pkg-config` behave identically there.

A consumer then needs one of:

```cmake
find_package(eafrdt 1.0 REQUIRED)          # eafrdt::eafrdt carries include dir, DLL define, threads, winmm
target_link_libraries(my_tool PRIVATE eafrdt::eafrdt)
```

```bash
clang -std=c23 -DEAFRDT_USE_DLL -I<prefix>/include my_tool.c \
      -L<prefix>/lib -llibeafrdt -o my_tool.exe   # add <prefix>/bin to PATH
```

```bash
pkg-config --cflags --libs eafrdt          # if your toolchain reads .pc files
```

`eafrdt_walk()` serialises concurrent callers internally (the reporting state is process-wide), so it is safe to call from threads but never runs two walks in parallel. The full CLI does not link the DLL — only `eafrdt-cli`, `eafrdt-consumer` and `test_capi` do.

### Raw compiler

```bash
# Linux
cc -std=c23 -O2 -Wall -Wextra -pthread \
   -Iinclude \
   src/main.c src/fw_num.c src/fw_str.c src/fw_globals.c src/fw_bin.c \
   src/fw_dec.c src/fw_dpd.c src/fw_fmt.c src/fw_walk.c src/fw_dump.c \
   src/fw_cui.c src/fw_plat.c \
   -o ea-FRDT
```

On Windows add `-lwinmm`. For a fully static Windows binary:

```bash
# Windows (MSYS2 clang64, recommended release flags)
C:\msys64\clang64\bin\clang.exe -std=c23 -Oz -flto=thin \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -static \
    -Iinclude src/*.c -lwinmm -o ea-FRDT
```

Do not link `libstdc++` / `libc++` anywhere: the tree contains no C++ translation unit, and pulling a C++ runtime in would only inflate the binary.

### Build matrix in CI

GitHub Actions (`.github/workflows/ci.yml`) builds and smoke-tests on four targets:

| Job | OS | Compiler |
|---|---|---|
| `linux-gcc` | ubuntu-24.04 | gcc (system, `-std=c23`) |
| `linux-clang` | ubuntu-24.04 | clang (system, `-std=c23`) |
| `windows-clang64` | windows-latest | clang (MSYS2 clang64, `-std=c23`) |
| `windows-ucrt64-gcc` | windows-latest | gcc (MSYS2 ucrt64, `-std=c23`) |

No `-Werror`; compiler warnings do not fail the job. The `linux-gcc` job also compiles and smoke-tests a static `ea-FRDT-linux-x86_64` release binary; `windows-clang64` uploads the static Windows executable. **macOS, BSD, ARM Linux, and RISC-V are not in CI and have never been tested** — if you get it building there, open a PR.

### Platform and compiler support

- **Prebuilt binaries:** Windows x86_64 and Linux x86_64 static executables are attached to Releases (Windows in a `.zip`, Linux as a gzip-compressed binary). Other platforms have never been tested.
- **Compiler:** C23, single language. GCC 13+ or Clang 16+. **MSVC is not supported and is intentionally excluded** — CMake hard-fails on it. The codebase is plain C23 with hand-rolled 128/256-bit integer helpers (`fw_u128`, `fw_u256`); no compiler bignum extension, no C++ compiler, no C++ runtime, no `extern "C"` shims.
- **Windows:** MSYS2 **clang64** (Clang, lld) and **ucrt64** (GCC) are both CI-gated builds; clang64 yields the smaller static binary.

## Quick start

```bash
# positional arg = delay_ms per step (0 = no throttle); f32, start 1.0, x1.02, walk to +inf
./ea-FRDT 0

# binary16, start at max-finite, multiply by 0.5, walk down to 0
./ea-FRDT 0 -m fp16 -a max-finite -k 0.5

# start from the smallest subnormal (independent flag, mutually exclusive with -a)
./ea-FRDT 0 -m fp32 -s

# decimal64 BID, 10 second timeout, quiet (no per-step output)
./ea-FRDT 0 -m dec64 -t 10 -q

# append hex / grouped binary bit representation in parentheses
./ea-FRDT 0 -m fp32 --bits hex
./ea-FRDT 0 -m fp4 --bits bin

# serialize every step's raw bytes (single format); 256-byte schema v2 header + payload
./ea-FRDT 0 -m f64 --dump walk.bin

# default 13-format chain, -j ALL (all logical-core task copies), dynamic pool
./ea-FRDT 0 -m all -j all

# only fp32 and fp64 in all-mode, refresh monitor every 500 ms
./ea-FRDT 0 -m all --only fp32,fp64 -r 500
```

## Command-line reference

### Positional argument

| Arg | Meaning |
|---|---|
| `delay_ms` | Milliseconds between steps; `0` = no throttle. In `-m all` the default is 10 ms. |

### Start value

| Flag | Meaning |
|---|---|
| `-a <x>` / `--start <x>` | Start at `x` (default `1.0`). Number, scientific notation, or `0x` raw bit pattern. |
| `-a min-normal` / `min` | Smallest **normal** positive number. |
| `-a max-finite` / `max` | Largest finite positive number. |
| `-s` / `--subnormal` | Smallest subnormal positive. Mutually exclusive with `-a`. |

### Step mode

| Flag | Meaning |
|---|---|
| `-k <r>` / `--factor <r>` | Multiply by `r` each step. Default `1.02`. |
| `-g mululp` | Multiply by `1 + 1 ULP`. |
| `-g addulp` | Add `1 ULP` to the mantissa. |
| `-g subulp` | Subtract `1 ULP` from the mantissa. |

### Display and output

| Flag | Meaning |
|---|---|
| `-f eng` / `sci` / `full` | Display notation. Default `eng`. |
| `-d <n>` / `--digits <n>` | Mantissa digits. Default `6`; `-1` = full precision. |
| `--bits hex` / `bin` / `off` | Append raw bit representation after the value. |
| `-q` / `--quiet` | Suppress live per-step monitor. `--json` and `--dump` imply quiet. |
| `--json` | Machine-readable JSON output. |
| `--dump <file>` | Single-format: binary-serialize every step's raw bytes (schema v2, dual CRC-32). |
| `--dump-endian little\|big` | Byte order for `--dump` records. |
| `--dump-packed` | Compact record width (tf32 tightens from 4 B to 3 B). |
| `--dump-raw` | Payload only, no 256-byte header (streams every step). |
| `--dump-no-header` | Alias of `--dump-raw`. |
| `--compare <file>` | Read-only baseline anchor: compare steps and exit reason. |
| `--dump-events <file>` | Single-format JSONL trace. |
| `--lang zh` / `en` | UI language. Default `zh`. |

### Concurrency and control

| Flag | Meaning |
|---|---|
| `-m all` | Dynamic worker-pool mode: each format gets `-j` task copies (default ALL = all logical cores); pool size is `min(total tasks, logical cores)`. A thread runs one format task at a time and immediately claims the next when done, never waiting for other formats. On a terminal the live block draws one line per pool thread; with stdout redirected rows print at the end. |
| `-j <spec>` | Task copies per chain format, positionally (`-j 4` = 4 for every format, last entry carries on to the rest; inclusive ranges such as `-j 1-4` expand to `1,2,3,4` and then keep 4; `all` = all logical cores). Tasks share a dynamic queue with no barrier. Hard pinning is on by default: pool thread k sits on `(base+k) % logical_cores` (base 0 unless `--pin <base>`). |
| `--thread-summary` | Append a per-thread summary table (or `threads` array in `--json`). `-m all` only. |
| `--sleep <v>` | Inter-task process pause: `system`/`auto` (default) or numeric clamped to 10..1000 ms. `-m all` only. |
| `--only <formats>` | Comma-separated subset in `-m all`. |
| `-t <s>` / `--timeout <s>` | Timeout in seconds. `0` = run to overflow/underflow. |
| `-l <n>` / `--loop <n>` | Loop count. `-1` = infinite. |
| `--steps <n>` | Stop after exactly N steps. |
| `--self-test` | Pure-logic preflight (CRC-32, DPD round-trip, BID metadata). |
| `--pin <core>` | Bind threads to cores. Single format: this thread (off by default). `-m all`: **hard-pinned by default** — pool thread k gets `(core+k) % logical_cores`, base 0 unless `--pin <base>` moves it. A failed bind degrades to unpinned and shows `*` in the live block; affinity is restored on exit. |
| `--boost` | Raise thread priority (single format only). |
| `--priority <level>` | Process-wide priority: `low` / `below-normal` / `normal` / `above-normal` / `high` / `realtime` (default `normal`; aliases `--prio`, `--process-priority`). Works in single-format, `-m all`, `--pairwise` and `--probe`; `high` / `realtime` print a red stability warning on stderr. |
| `--max-seconds <s>` | Wall-clock hard cap. |
| `--preset iron` / `--iron` | Single format: boost + 60 s wall cap. |
| `--pairwise <A,B>` | Same-start compare (whitelisted pairs). |
| `--sample-window <ms>` | Throughput distribution per window. |
| `--probe boundaries` | Fixed-32-step batch table (8 formats × 4 starts). |

### Safety

Hard exits (code `2`) on invalid input: bad factor, unknown format, invalid flag values, conflicting special starts, malformed `0x` patterns, a missing positional `delay_ms` (one stderr line instead of the help page), etc. Rejection paths never emit a partial JSON record. Slow-format warnings go to stderr and are never silenced by `-q` (`stdout` stays machine-readable); in `-m all` the yellow `[!]` / red `[!!!]` notes are still followed by the 10 s y/n gate.

Single-format runs end with one `TOTAL <n> steps · <reason> · wall <t>` footer, including quiet runs; `--json` suppresses it and `-m all` still closes with its summary table.

An interactive single-format run prints three blocks around the live line:

- **engine** — format name/token, engine family and record width, bit-field split and bias, max finite and min subnormal, significand or digit budget, start value with its bit pattern, factor (rendered plus raw double), timeout / refresh / delay.
- **live line** — `[steps/total] FMT = value · elapsed · steps/s · %` with the bit pattern appended under `--showbits`. The `total` half only appears when `--steps` fixes a budget.
- **summary** — grouped step count, exit reason, final value, wall clock with throughput, peak rate for `--sample-window`, and the dump path/size when `--dump` is on; the historical `TOTAL …` footer stays the last line.

`-q`, `--json`, `--dump` and `--dump-events` keep the old terse behaviour (footer only). `-m all` tables carry `engine`, per-format `steps/s`, a `total` row and a wall-clock/aggregate-rate footer.

## Exit reasons

`overflow->inf` · `underflow->0` · `identity->stop` · `safety->limit` · `timeout` · `nan->nan` · `fixed-steps`. Outer control: `cancelled`. Ctrl+C exits via `_Exit(130)` with no summary and no record.

## Limitations

- The step counter is `fw_u128` (two 64-bit words, hand-rolled carry); the x87 64×64 and the fp128 112×112 products go through `fw_u128_mul64` / `fw_u256_mul`; dec128 BID uses `fw_u256`. Nothing uses `__int128`, `long double` or a compiler bignum extension.
- DPD32/64/128 and dec128 are excluded from default `-m all` (13 of 17) because they are much slower; enable with `--only`.
- No MSVC, no C++ compiler in the build graph at all. No GPU offload. No WebAssembly target yet.
- **Other platforms (macOS, BSD, ARM, RISC-V) have never been tested** — if you get it building, open a PR.

## Disclaimer

This is an extreme microarchitecture stress tool. `-l -1` without `-t` fully saturates every CPU core. Long full-load runs may cause thermal throttling, fan noise, hardware wear, or system instability. Ensure adequate cooling. You run this at your own risk.

## Architecture

```
include/
  fw.h                enums, u128/u256 step counter, fw_val tagged union, fw_result, globals
  fw_fmt.h            format registry, per-family engine prototypes, fw_walk_format
  fw_str.h            string builder, bit strings, number formatting, parsing
  fw_dump.h           schema v2 dump layer (header, CRC-32, records)
  fw_cui.h            single presentation layer: colours, number grouping, tables, labels
  fw_plat.h           OS abstraction: thread affinity, timer, core count, threads
src/
  fw_internal.h       cross-module internals
  fw_num.c            hand-rolled u128 / u256 arithmetic
  fw_str.c            sb, bit strings, render, parse
  fw_globals.c        globals, bilingual strings, throughput sampling
  fw_bin.c            binary families: FK_BIN, FK_X87, FK_Q128
  fw_dec.c            decimal BID: FK_DEC, FK_BIGDEC
  fw_dpd.c            decimal DPD + dpd_encode3/decode3
  fw_fmt.c            format registry, family dispatch, shared rendering, packing
  fw_walk.c           the single stepping driver for all 17 formats
  fw_dump.c           dump v2 writer + CRC32
  fw_cui.c            terminal presentation
  fw_plat.c           Win32 / POSIX platform layer + worker threads
  main.c              argv parsing, dispatch, JSON, self-test, probe, pairwise
libeafrdt/            C-ABI shared library (libeafrdt.dll), DLL-linked host, C API test
examples/             external-consumer example (consumer.c + standalone CMake project)
cmake/                eafrdtConfig.cmake.in, eafrdt.pc.in (find_package / pkg-config)
tests/                run_tests.ps1 + verify_endian.py / verify_raw.py / verify_cli_contract.ps1
                      + run_param_matrix.ps1 / run_format_matrix.ps1
                      + verify_parity.ps1 + oracle_fp128.py / oracle_dec128.py
dump_inspect.py       schema v2 validator
```

Key design choices:

- **One engine, 17 formats.** A format is a registry row (kind + parameters); `fw_walk_format` has no per-format copy and no function pointers per step.
- **Plain struct values.** `fw_val` is a 112-byte struct (sign/exp/man/lo, a `kind` tag and a decimal digit buffer), so there is no virtual dispatch and no heap value object.
- **Value-copy everything.** Workers own their params and format chain; no shared mutable state.
- **No per-worker shared state.** Each worker keeps its state on its own stack and writes only its own `worker_arg`; results are merged per format after join, so there is no cache line to pad and no lock to take.
- **Core pinning.** Windows `SetThreadAffinityMask`, Linux `pthread_setaffinity_np`. No-op where unsupported.
- **Pure software formats.** x87/fp128 in integer arithmetic; dec128 on `fw_u256`. No `long double`, no libquadmath, no `__int128`.
- **DPD is self-checking.** The pack→unpack round-trip is exercised by `--self-test` (1017 checks, `FAILS=0`).

## Repository layout

```
include/   fw*.h — base types, format registry, dump, CUI, platform
src/       12 C23 translation units: main + numerics + engines + walk/dump/cui/plat
docs/      paired CN/EN documentation
libeafrdt/ optional C-ABI shared library (DLL) + C ABI/CLI/test sources
backup/    the retired C++23 implementation, kept for reference and bit-parity diffing
tests/     contract, endian, raw-dump and CLI verifiers
assets/    logo sources and the real-output terminal snapshot (demo-terminal.svg)
.github/workflows/ci.yml   Build + smoke test (Linux GCC, Linux Clang, Windows clang64, Windows ucrt64 GCC)
CMakeLists.txt   project(ea_FRDT LANGUAGES C), C_STANDARD 23
SUPPORT.md  where to ask and what to include in a report
ROADMAP.md  current priorities, candidates, and non-goals
LICENSE    MIT
```

## Community and support

- **Questions, build help, result comparisons:** [GitHub Discussions](https://github.com/rtsd5022s/ea-FRDT/discussions) ([welcome post](https://github.com/rtsd5022s/ea-FRDT/discussions/2))
- **Bug reports and feature requests:** [Issues](https://github.com/rtsd5022s/ea-FRDT/issues/new/choose) — templates ask for OS, CPU, gcc/clang version, commit/version, command, and output
- **Reporting guide:** [SUPPORT.md](SUPPORT.md)
- **Roadmap and non-goals:** [ROADMAP.md](ROADMAP.md)
- **Security issues:** follow [SECURITY.md](SECURITY.md), do not open a public issue

## License

MIT. See `LICENSE`.

<sub>The algorithm may misbehave occasionally.</sub>

<sub><sub><sub><sub><sub><sub><sub><sub><sub><sub><sub>Extreme Architecture - Floating-point Rigorous Devil Test</sub></sub></sub></sub></sub></sub></sub></sub></sub></sub></sub>
