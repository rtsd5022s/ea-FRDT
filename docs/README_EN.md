# ea-FRDT — English Overview

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.


> **Platform note:** Prebuilt binary is Windows x86_64 only. CI builds on three targets: Ubuntu (GCC + Clang) and Windows (MSYS2 clang64). **macOS/BSD/ARM Linux/RISC-V have never been tested** — if you get it building there, open a PR.
>
> **Compiler requirements:** C23. GCC 13+ or Clang 16+. MSVC is refused at configure time. CMake 3.20+.
>
> **Windows target hard guard:** Every header starts with `#if defined(_WIN32) && !defined(__MINGW32__) #error ...`, which rejects both MSVC cl.exe **and** LLVM's `x86_64-pc-windows-msvc` clang. On Windows the supported builds are MSYS2 **clang64** (target `x86_64-w64-mingw32`, ships lld, supports thin LTO, smaller output) and **ucrt64** (GCC); both run the full CI gate.

**ea-FRDT** (Floating-point Rigorous Devil Test) is a C23 command-line tool that walks a floating-point number upward (or downward) step by step until it hits overflow, underflow, or a safety limit. It supports 17 float formats spanning binary and decimal, hand-rolled bit-level simulations, and a dynamic worker-pool stress mode that pins every pool thread to a core by default: each thread runs one format task at a time and immediately claims the next when done, with no format barrier.

This is not a benchmark that reports GFLOPS. It starts from a value and applies a fixed step (multiply by a factor, multiply by `1 + 1 ULP`, add `1 ULP`, or subtract `1 ULP`), printing each result (or staying silent in quiet mode) until the format can no longer represent the number. The point is to see at which step, with which hex pattern, and after how many operations a given format breaks.

**Build philosophy:** smallest static binary first — the release build weighs in at ~600–800 KB on Windows (Clang `-Oz` + ThinLTO + `-static` + section GC + symbol strip, zero external DLLs), and resident memory sits around 500–750 KB at rest. No GUI, no third-party runtime, no telemetry, no GPU path.

## Documentation (same directory)

### English

- [This README](README_EN.md) — overview, command-line flags, exit reasons
- [Parameter reference](PARAMETERS_EN.md) — every CLI flag, default, valid range, verbatim from source
- [Implementation](IMPLEMENTATION_EN.md) — all 17 formats, modules, concurrency model, BID/DPD paths
- [fw_u256 internals](UINT256_EN.md) — hand-rolled big-integer design, schoolbook multiply, div10 short division
- [Working principles](WORKING_EN.md) — runner and state machine
- [Single-thread mode](MODE_SINGLE_EN.md) — per-format walk, step modes, start values
- [Dynamic worker-pool mode](MODE_ALL_EN.md) — dynamic format-task queue, `-j ALL` default, core pinning, per-thread summary
- [Risks](RISKS_EN.md) — thermal, power, system-stability disclaimers
- [Testing dishonesty](TESTING_DISHONESTY_EN.md) — why industry benchmarks hide edge cases
- [ISA boundaries](ISA_BOUNDARIES_EN.md) — x86/ARM/RISC-V/MIPS/PowerPC/SPARC/GPU/Wasm float support
- [Origin story](ORIGIN_EN.md) — how the project grew from a short script to a 17-format stress tool
- [FAQ](FAQ_EN.md) — common questions and edge cases
- [Baseline](BASELINE_EN.md) — reference step counts and known-good anchors
- [Complexity](COMPLEXITY_EN.md) — per-step software cost of all 17 formats, FP32 = 1× baseline; structural tiers, asymptotic order, throughput anchors

### 中文

- [README](README_CN.md) — 项目概述、命令行参数、退出原因
- [参数完整参考](PARAMETERS_CN.md) — 每个命令行参数、默认值、取值范围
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

## Why this exists

Standard floating-point benchmarks (SPEC CPU, MLPerf, vendor math-library benchmarks) measure throughput on realistic workloads with well-behaved inputs. They do not answer the engineering questions that matter when verifying a compiler, debugging a microarchitecture, or auditing a decimal finance pipeline:

- How many steps from `1.0` × `1.02` to overflow `binary128`?
- When adding `1 ULP` repeatedly to a `decimal64` BID number, at which decimal boundary does the coefficient carry wrap?
- If 8 threads are pinned to 8 cores and each runs the full chain, can the OS still schedule Ctrl+C?
- What does the bit pattern look like when a hand-rolled `fp8-e4m3` flips normal → subnormal → infinity?

## Build

### Requirements

- C23 compiler: GCC 13+ or Clang 16+. MSVC is intentionally unsupported; `CMakeLists.txt` stops with `FATAL_ERROR` if it sees MSVC.
- CMake 3.20+ (recommended) or a raw compiler invocation.
- Windows: `winmm` for the high-resolution timer (`timeBeginPeriod`).
- No external dependencies: no libquadmath, Boost, or Eigen. Code lives in `include/` and `src/`.

### CMake

```bash
cmake -B build
cmake --build build -j
```

CMake builds `Release` by default, enables `-Wall -Wextra`, and names the executable `ea-FRDT`. The same build also produces `libeafrdt.dll`, `eafrdt-cli`, `test_capi` and `eafrdt-consumer`; `cmake --install` then installs the DLL, `c_api.h`, a `find_package(eafrdt)` config and a pkg-config file (see `libeafrdt/README.md`).

### Raw compiler

```bash
# Linux
cc -std=c23 -O2 -Wall -Wextra -pthread -Iinclude \
    src/main.c src/fw_num.c src/fw_str.c src/fw_globals.c src/fw_bin.c \
    src/fw_dec.c src/fw_dpd.c src/fw_fmt.c src/fw_walk.c src/fw_dump.c \
    src/fw_cui.c src/fw_plat.c -o ea-FRDT

# Windows (MSYS2 clang64, recommended release flags)
C:\msys64\clang64\bin\clang.exe -std=c23 -Oz -flto=thin \
    -ffunction-sections -fdata-sections -Wl,--gc-sections -static \
    -Iinclude src/*.c -lwinmm -o ea-FRDT
```

clang64 uses its own compiler-rt/lld. There is no C++ runtime to link, so `-static-libstdc++` does not apply at all; `-static` alone yields a self-contained binary. The optimized release link has been regression-tested and measures 120,832 bytes (about 118 KB) on Windows. For microarchitectural targets add `-march=x86-64-v2`, `-march=x86-64-v3`, or `-march=native`.

## Quick start

```bash
# positional arg = delay_ms (0 = no throttle); f32, start 1.0, x1.02
./ea-FRDT 0

# binary16, max-finite start, x0.5, walk down to 0
./ea-FRDT 0 -m fp16 -a max-finite -k 0.5

# smallest subnormal start (independent flag, mutually exclusive with -a)
./ea-FRDT 0 -m fp32 -s

# dec64 BID, 10 s timeout, quiet
./ea-FRDT 0 -m dec64 -t 10 -q

# hex / grouped binary bit representation in parentheses
./ea-FRDT 0 -m fp32 --bits hex
./ea-FRDT 0 -m fp4 --bits bin

# dump every step (single format); 256-byte schema v2 header (header+payload dual CRC-32, explicit length/geometry) + payload
./ea-FRDT 0 -m f64 --dump walk.bin

# default 13-format chain, -j ALL (all logical-core task copies), dynamic pool; -j 3 = 3 copies per format (last entry carries on; hard-pinned)
./ea-FRDT 0 -m all -j 3
```

## Supported formats

| Group | Formats | Notes |
|---|---|---|
| Binary | `f16`/`fp16` `f32`/`fp32` `f64`/`fp64` | IEEE binary16/32/64 stepped with integer significand arithmetic (no FPU in the step path); only the start value enters through `double` |
| Bit-level (hand-rolled) | `fp4` `fp6` `fp8-e4m3` `fp8-e5m2` `bf16` `tf32` | Software sign/exponent/mantissa, parameterized E/M/bias |
| Pure software | `x87` `fp128` | 80-bit x87 and 128-bit binary128 in integer arithmetic; no libquadmath |
| Decimal BID | `dec32` `dec64` `dec128` | IEEE 754-2008 binary integer decimal; dec128 uses hand-rolled `fw_u256` |
| Decimal DPD | `dpd32` `dpd64` `dpd128` | IEEE 754-2008 densely packed decimal; digit-array arithmetic, real pack→unpack self-check |

The default `-m all` chain has 13 of 17 formats: DPD32/64/128 and Dec128 are excluded (pure-decimal paths, much slower); add them with `--only dpd32,dpd64,dpd128,dec128` (or run them singly). The confirmation gate appears only in `-m all`: inclusion of DPD32/64/128 or `dec128` raises a level-2 red `[!!!]`; a level-1 yellow `[!]` covers other cases (e.g. `-l -1` without `-t`, or a tiny factor). Press `y` within 10 s to continue; another key or timeout prints `cancelled` and exits 1. Single-format mode skips the gate (it prints the warnings straight to stderr).

## Command-line reference

### Positional argument

| Arg | Meaning |
|---|---|
| `delay_ms` | First positional value: ms between steps; `0` = no throttle. The start value is **not** positional — use `-a`. In single mode a missing positional prints help; in `-m all` the default delay is 10 ms. |

### Start value

| Flag | Meaning |
|---|---|
| `-a <x>` / `--start <x>` | Start at `x` (default `1.0`): number, scientific/engineering notation, or `0x` raw bits; negatives walk toward `-inf`. |
| `-a min-normal` / `min` | Smallest **normal** positive number (`minnormal`/`normmin` aliases). |
| `-a max-finite` / `max` | Largest finite positive number (`maxfinite`/`infmax` aliases). |
| `-s` / `--subnormal` | Smallest subnormal positive number; mutually exclusive with `-a`. |

### Step mode

| Flag | Meaning |
|---|---|
| `-k <r>` / `--factor <r>` | Multiply by `r` each step (default `1.02`); `>1` upward, `0<r<1` downward; `0`/negative/NaN/Inf rejected. |
| `-g x1.02` / `x102` | Multiply by factor (default). |
| `-g mululp` | Multiply by `1 + 1 ULP`. |
| `-g addulp` | Add `1 ULP` to the mantissa. |
| `-g subulp` | Subtract `1 ULP` from the mantissa (descending). |

### Display and output

| Flag | Meaning |
|---|---|
| `-f eng`/`sci`/`full` | Display notation; `eng` default. |
| `-d <n>` / `--digits <n>` | sci/eng decimals; default `6`, `-1` full, range `0..100`. |
| `--bits hex`/`bin`/`off` (`--showbits`) | Append bit representation; `bin` groups sign/exponent/coefficient; default `off`. |
| `-q` / `--quiet` | Suppress live/finish lines for every single format; results are still captured, and the run ends with one `TOTAL <n> steps · <reason> · wall <t>` footer. `--json` omits that footer; `--dump`/`--dump-events` imply quiet but keep it. |
| `--json` | One machine-readable JSON object per run; no ANSI/progress. |
| `--dump <file>` | Single-format only: fixed 256-byte schema v2 header (`0x10` header CRC-32, `0x14` payload CRC-32, `0x18` payload bytes, `0x20` record count, `0x28` record size) + records at `256..EOF`; `dump_inspect.py` recomputes both CRCs and the `count×size=payload_bytes` geometry. `-m all` emits only a flags bit2=empty stub, no records. |
| `--dump-endian little`/`big` | Record byte order; `little` default; single-format `--dump` only, stored at `0x0A`. |
| `--dump-packed` | Compact record width (e.g. tf32 = 3 B); default natural width; single-format `--dump` only, width stored at `0x28`. |
| `--dump-raw` / `--dump-no-header` | Raw-stream modifier for `--dump` (two equivalent aliases): omit the 256B header, write a continuous bit stream from offset 0 (no u128 step prefix, no CRC/length header); single format only, width follows packed and order follows endian; unsupported in `-m all` (file discarded); no magic, not validated by `dump_inspect.py`. |
| `--compare <file>` | Read-only baseline compare: locate the last record by format and compare deterministic steps and reason; mismatches go to `stderr` as `[compare] ... MISMATCH`; exit code unchanged; the run and the anchor file are untouched. |
| `--dump-events <file>` | Single-format JSONL trace (`start`/`exit`: reason/steps/value/elapsed_ms); implies quiet; rejected in `-m all`; default off, step baseline unaffected. |
| `--lang zh`/`en` | UI language; default `zh`. |

### Concurrency and control

| Flag | Meaning |
|---|---|
| `-m all` | Dynamic worker-pool mode: each format gets `-j` task copies (default ALL = all logical cores); pool size is `min(total tasks, logical cores)`. A thread runs one format task at a time and immediately claims the next when done, never waiting for other formats. On a terminal the live block draws one line per pool thread; with stdout redirected rows print at the end. |
| `-j <spec>` / `--jobs <spec>` | Task copies per chain format, positionally: omitted or `all` = all logical cores; `-j 4` = 4 copies for every format (last entry carries on); `-j 1,2,4` in order; inclusive ranges work too (`-j 1-4` equals `1,2,3,4`, mixed forms like `all,2` accepted); empty, negative, descending/truncated and malformed tails exit 2. Tasks share a dynamic queue with no barrier; hard-pinned by default: pool thread k binds to `(base+k) % logical_cores`, base 0 unless `--pin <core>` shifts it. |
| `--thread-summary` (aliases `--threads-summary` / `--show-threads` / `--per-thread`) | Append a per-thread summary table (thread/core/tasks/steps/elapsed/rate/last format/last value); `--json` adds a `threads` array; `-m all` only. |
| `--sleep <v>` (aliases `--sleep-ms` / `--process-sleep`) | Inter-task process pause: `system`/`auto`/`default` (default) follows the OS; numeric ms clamped to 10..1000; `-m all` only, single-format use exits 2. |
| `--only <formats>` / `--modes <formats>` | Subset in `-m all`; duplicate names/aliases are deduplicated so a format is never counted twice; empty value, trailing comma or unknown format exits 2. |
| `-t <s>` / `--timeout <s>` | Seconds; `0` = until termination (default). |
| `-l <n>` / `--loop <n>` | `1` default (`0`→1), `-1` infinite, `>1` repeats (cap 1,000,000). |
| `-r <ms>` / `--refresh <ms>` | Monitor refresh; default `0` (every step), `1000` ms in `-m all`. |
| `--steps <n>` | Stop after exactly N steps (JSON token `fixed`, terminal/footer text `fixed-steps`; default `0`=off, complementary to wall-clock `-t`); applies to all 17 formats including DPD×3; invalid value exits 2; default behavior unchanged. |
| `--self-test` | Pure-logic preflight (CRC-32 / DPD round-trip / BID bit-width metadata / hex parse / sanitize); prints `CHECKS=n FAILS=n` and exits without stressing. |
| `--pin <core>` | Bind threads to cores. Single format: this thread (off by default). `-m all`: **hard-pinned by default** — pool thread k uses `(core+k) % logical_cores`, with the base defaulting to 0 and an explicit value only shifting it. Negative or out-of-range → exit 2; a failed bind degrades to unpinned (live block marks it `*`); affinity is restored on exit. |
| `--boost` | Single format only: raise thread priority (default off); rejected in `-m all` (exit 2); restored on exit; no-op where unsupported. |
| `--priority <level>` (aliases `--prio` / `--process-priority`) | Process-wide priority, default `normal` (not touched unless passed); levels `low` / `below-normal` / `normal` / `above-normal` / `high` / `realtime` (case-insensitive; aliases `idle` / `below` / `above` / `rt` also accepted). Windows maps to process priority classes, POSIX to nice 19/10/0/-5/-10, and realtime to `SCHED_RR` priority 1; applies to single-format, `-m all`, `--pairwise` and `--probe`. `high` / `realtime` print a red `[!!!]` warning on stderr (possible system instability/unresponsiveness); if the OS refuses the change a yellow warning is printed and the run continues; unknown/missing value exits 2. |
| `--max-seconds <s>` | Wall-clock cap independent of `-t` (default `0`=off); expiry still maps to `timeout` (no new reason enum); invalid value exits 2. |
| `--preset iron` / `--iron` | Single format only: enables boost; 60 s default cap when `--max-seconds` absent; never auto-pins, no temperature readout/auto-throttle (only a `[iron]` stderr advisory); rejected in `-m all` (exit 2). |
| `--pairwise <A,B>` / `--crosscheck` | Standalone same-start compare (whitelist `dec32,dpd32` / `dec64,dpd64` / `f32,tf32`); prints `MATCH`/`DIFF` on steps/reason; mutually exclusive with walk/concurrency/dump/scheduling switches (exit 2). |
| `--sample-window <ms>` | Quiet/JSON-only per-window steps/s `min/avg/p95/max`; default off, and the default JSON omits the `throughput` block when off. |
| `--probe boundaries` | Standalone fixed-32-step batch table: 8 quick formats × 4 starts = 32 cells; never runs the natural-termination chain and does not move the baseline; conflicts with the walk/scheduling switches (exit 2). |

### Safety

Hard exits (code `2`, stderr) on invalid input only: zero/negative/non-finite factor, unparseable start, unknown format/flag, out-of-range `--loop`, malformed `0x` pattern, conflicting special starts, missing positional `delay_ms` (one line, no help-page reprint, and no JSON record from a rejected run). Non-fatal warnings are confirmed in `-m all` (level-1 yellow `[!]`, level-2 red `[!!!]`; `y` within 10 s else `cancelled` with exit `1`): `-l -1` with `-t 0` (level-1, warns rather than rejects), `-k < 1e-10` (level-1), included DPD×3 and Dec128 (level-2); single-format runs print those warnings straight to stderr with no interactive gate. User strings in errors are sanitized against ANSI/C0 injection.

## Exit reasons

Seven enumerated driver reasons:

- `overflow->inf`; `underflow->0`; `identity->stop` (no progress); `safety->limit` (step counter `2^120`); `timeout`; `nan->nan` (tested first, unreachable from a finite start); `fixed-steps` (only from `--steps <n>`; the JSON token stays `fixed`).

Outer control messages (not enum reasons): `cancelled` (DPD/dec128 confirmation declined or timed out, exit `1`). Ctrl+C carries no message: the SIGINT handler restores console state, then `_Exit(130)` with no summary.

## Known compromises

- The step counter is `fw_u128` (two 64-bit words, hand-rolled carry); x87 and fp128 mantissa products run through `fw_u128_mul64` / `fw_u256_mul`; dec128(BID) coefficients use hand-rolled `fw_u256`. Nothing in the tree uses `__int128`, `long double` or a compiler bignum extension.
- DPD32/64/128 and Dec128 are excluded from the default `-m all` chain (13 of 17); enable via `--only`.
- No MSVC, no GPU offload, no WebAssembly target yet. The step path uses no floating-point arithmetic at all: every format, including f16/f32/f64, is stepped with integer significand arithmetic.

## Architecture (modular layout)

```
include/
  fw.h                 enums, u128/u256 step counter, fw_val tagged union, fw_result, globals
  fw_fmt.h             format registry row, per-family prototypes, fw_walk_format
  fw_str.h             string builder, bit strings, number formatting, parsing
  fw_dump.h            schema v2 dump layer API
  fw_cui.h             single presentation layer (colours, grouping, tables, labels)
  fw_plat.h            OS layer: affinity, timer, core count, threads
src/
  fw_internal.h        cross-module internals
  fw_num.c             hand-rolled u128 / u256 (no __int128, no compiler bignum)
  fw_str.c             sb, bit strings, render, parse
  fw_globals.c         globals, bilingual strings, throughput sampling
  fw_bin.c             FK_BIN / FK_X87 / FK_Q128: binary, x87 and binary128 engines
  fw_dec.c             FK_DEC / FK_BIGDEC: decimal32/64 (uint64 coefficient) and decimal128 (digit string)
  fw_dpd.c             decimal DPD digits + dpd_encode3/decode3 tables
  fw_fmt.c             format registry, family dispatch, shared rendering, record packing
  fw_walk.c            the single stepping driver for all 17 formats
  fw_dump.c            dump v2 writer + CRC32
  fw_cui.c             terminal presentation
  fw_plat.c            Win32 / POSIX platform layer + worker threads
  main.c               argv parsing, dispatch, JSON, self-test, probe, pairwise
libeafrdt/             C ABI (c_api.c/h), DLL-linked host (cli_main.c), C ABI test (test_capi.c)
examples/              external-consumer example (consumer.c + standalone CMake project)
cmake/                 eafrdtConfig.cmake.in, eafrdt.pc.in
tests/                 run_tests.ps1 (8 steps) + verify_endian.py / verify_raw.py /
                       verify_cli_contract.ps1 / verify_parity.ps1 / oracle_fp128.py / oracle_dec128.py
dump_inspect.py        schema v2 validator: header+payload dual CRC-32, size and record-geometry checks, exit codes, legacy tolerance
```

Key choices: one tagged union `fw_val` (`kind`/`sign`/`inf`/`exp`/`man`/`lo`/`coeff[40]`/`digits[34]`) carries every format, so dispatch is a `switch` on `kind` with no function pointers per step; parameters are copied by value per worker; worker slots are cache-line aligned to avoid false sharing; `SetThreadAffinityMask`/`pthread_setaffinity_np` with graceful unpinned fallback (hard pinning on by default in `-m all`); no `long double`/`__float128`/libquadmath and no `__int128`; u128/u256 are hand-rolled in `fw_num.c`; DPD keeps decimal digits in a fixed `uint8_t digits[34]` array and runs a real pack→unpack self-check at startup.

## Output samples

Single mode, non-quiet (`ea-FRDT 0 -m dec32 --steps 3 --showbits hex`, ANSI stripped):

```
ea-FRDT 1.0.7 · C23 integer core
Clang 23.1.3 · Intel(R) Core(TM) i7-6700 CPU @ 3.40GHz
8 logical / 4 physical threads · high-resolution timer
--------------------------------------------------------------------------

▌ engine ────────────────────────────
  format         Dec32[BID] (dec32) · FK_DEC · 4 B/step
  layout         1 + 5 + 6 + 20 bits · BID
  range          max 9.999999e+96 · min 1.000000e-101
  precision      7 decimal digits · emax 96 · bias 101
  start          default · 1.000000e+0 · 0x25F00000
  factor         1.020000e+0 (step multiplied, raw double 1.02)
  limits         timeout 0 s · refresh every step · delay 0.000 ms

[               0/3] Dec32[BID] = 1.000000e+0      0.000 ms           - steps/s    0%  0x25F00000
[               1/3] Dec32[BID] = 1.020000e+0      0.037 ms      26.8 K steps/s   33%  0x25F04E20
[               2/3] Dec32[BID] = 1.040400e+0      0.298 ms       6.7 K steps/s   67%  0x25F09DD0
[               3/3] Dec32[BID] = 1.061208e+0      0.351 ms       8.5 K steps/s  100%  0x25F0EF18

▌ summary ────────────────────────────
  steps          3
  reason         fixed-steps
  final          1.061208e+0  (step cap reached)
  wall           0.351 ms · 8.5 K steps/s
TOTAL 3 steps · fixed-steps · wall 0.351 ms
```

The bracketed counter shows `done/total` only when `--steps` fixes a budget; the bit pattern is appended under `--showbits hex|bin`. The summary gains a `throughput` row under `--sample-window` and a `dump` row under `--dump`.

`-q`/`--json`/`--dump`/`--dump-events` keep the old terse shape: footer only (`--json` prints none). The `-m all` table is now `format / engine / steps / elapsed_ms / steps/s / reason / final_value`, followed by a `total` row and a wall-clock plus aggregate-rate footnote.

Every single-format run closes with that `TOTAL` footer, quiet or not (omitted under `--json`, which owns stdout; `--dump`/`--dump-events` imply quiet yet keep the footer). `-m all` never prints it and still ends with its summary table.

## Risks of format-serial mode

Pinned workers can starve the OS (pin fewer cores on small machines); sustained 100% load causes thermal throttling; included DPD workers stay loaded longer; always pair `-l -1` with `-t`; this tool targets test machines, not production hosts.
