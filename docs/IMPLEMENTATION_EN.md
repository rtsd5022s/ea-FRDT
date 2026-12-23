# ea-FRDT Current Implementation

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.


## Project positioning

ea-FRDT (Extreme Architecture - Floating-point Rigorous Devil Test) is a C23 command-line floating-point stress tool. It starts from a floating-point value and steps repeatedly (multiply by a factor, multiply by relative ULP, add absolute ULP, or subtract absolute ULP), printing the result at each step (or staying quiet under `-q`) until the format overflows to infinity, underflows to zero, reaches the `2^120` safety counter, times out, or stops with no progress. The tool does not report GFLOPS. It answers one question: **at which step, with which bit pattern, and after how many operations does this format break**.

It supports 17 formats through six engine kinds registered in one table: `FK_BIN` (fp4/fp6/fp8-e4m3/fp8-e5m2/f16/bf16/tf32/f32/f64), `FK_X87`, `FK_Q128` (binary128), `FK_DEC` (dec32/dec64), `FK_BIGDEC` (dec128) and `FK_DPD` (dpd32/64/128). Every kind steps with integer significand arithmetic — no `float`, `double` or `long double` participates in a step. Concurrent mode (`-m all`) walks the chain one format at a time: each format starts `-j` workers (1 by default) running its full chain, and the next format begins only after the current one has ended; **hard-pinned by default** (worker k of each format is bound to logical core `(base+k) % logical_cores`, base 0 unless `--pin <base>` shifts it) with no priority boost.

## The 17 formats

`-m all` iterates the fixed enum order below; the default chain omits entries 9, 12, 15, 16 (DPD32/64/128 and Dec128), i.e. 13 of 17, addable via `--only`.

| # | Format | Width | Path | Notes |
|---|---|---|---|---|
| 0 | FP4 (E2M1) | 4 | Bit-level | Smallest experimental format |
| 1 | FP6 (E3M2) | 6 | Bit-level | Same family |
| 2 | FP8 E4M3 | 8 | Bit-level | OCP FP8 |
| 3 | FP8 E5M2 | 8 | Bit-level | IEEE 8-bit float |
| 4 | FP16 | 16 | FK_BIN | integer simulation of binary16 |
| 5 | BF16 | 16 | Bit-level | Brain Float, 8-bit exponent |
| 6 | TF32 | 19 | Bit-level | TensorFloat-32, 8 exp + 10 mantissa |
| 7 | FP32 | 32 | FK_BIN | integer simulation of binary32 |
| 8 | Dec32[BID] | 32 | BID | IEEE 754 decimal |
| 9 | DPD32 | 32 | DPD | IEEE 754 densely packed decimal |
| 10 | FP64 | 64 | FK_BIN | integer simulation of binary64 |
| 11 | Dec64[BID] | 64 | BID | IEEE 754 decimal |
| 12 | DPD64 | 64 | DPD | IEEE 754 densely packed decimal |
| 13 | x87 | 80 | Pure software | 80-bit extended, pure integer simulation |
| 14 | FP128 | 128 | Pure software | binary128, 112-bit mantissa, 224-bit intermediate |
| 15 | Dec128[BID] | 128 | FK_BIGDEC | 34-digit decimal coefficient, hand-rolled u256 for packing |
| 16 | DPD128 | 128 | DPD | IEEE 754 densely packed decimal |

## Module architecture

The codebase is modular: 6 public headers in `include/`, one internal header plus 11 translation units in `src/`, and the library/example/packaging trees beside them. Each engine family is one source file; there is no per-format translation unit.

```
include/
  fw.h              Enums (FmtId/StepMode/DispFmt/StartKind/ShowBits), u128 step counter,
                    fw_val tagged union, fw_result, global timeout state
  fw_fmt.h          Format registry row (id/name/token/alias/kind/bytes/E/M/bias/sig/emax/
                    dbias/exp_bits), per-family prototypes, fw_walk_format
  fw_str.h          String builder (fw_sb), bit strings, number formatting, parse_number
  fw_dump.h         Schema v2 dump layer entry points
  fw_cui.h          Single presentation layer: grouped numbers, elapsed/count formats, table rules, labels
  fw_plat.h         OS abstraction: affinity, high-res timer, core counts, thread handles
src/
  fw_internal.h     Internals shared across modules (u128/u256 helpers, engine prototypes)
  fw_num.c          Hand-rolled u128/u256: 32-bit limb multiply, shift, add-at, div10, bit length,
                    decimal conversion. No __int128, no compiler bignum
  fw_str.c          String builder, bit strings, render, parse
  fw_globals.c      Globals, bilingual strings, throughput sampling
  fw_bin.c          FK_BIN (fp4...f64), FK_X87, FK_Q128: bin_mul/x87_mul/q128_mul and their packs
  fw_dec.c          FK_DEC (dec32/64, uint64 coefficient) and FK_BIGDEC (dec128, 34-digit string)
  fw_dpd.c          FK_DPD: uint8_t digits[34], dpd_encode3/decode3, pack/unpack self-check
  fw_fmt.c          Registry, family dispatch, shared rendering, record width/packing
  fw_walk.c         The single stepping driver for all 17 formats
  fw_dump.c         v2 writer + CRC32
  fw_cui.c          Terminal presentation
  fw_plat.c         Win32 / POSIX platform layer + worker threads
  main.c            main(), option parsing (including --pairwise/--probe), single-format dispatch,
                    256-byte schema v2 header, ALL-mode per-format worker scheduling, JSON, self-test
```

## Core data structures

**fw_u128 / fw_u256**: `uint64_t w[2]` / `w[4]`, little-endian word order. `fw_u128_mul64` is a 64×64→128 split into 32-bit quarters (no `__int128`); `fw_u256_mul` is a schoolbook 4×4 partial-product loop whose carry is folded with two explicit overflow tests, `fw_u256_mul128` reuses an `u256_add_at` carry-propagating add; `fw_u256_shr/shl`, `fw_u256_div10`, `fw_u256_bit_length` and `fw_u256_to_dec` complete the set.

**dec32 / dec64 (FK_DEC)**: coefficient in `fw_val.man` (`uint64_t`) plus `exp`; multiply keeps an exact 128-bit product (`fw_u128_mul64`) and rounds once, half-to-even, at the format's digit count.

**dec128 (FK_BIGDEC)**: coefficient is a NUL-terminated decimal string in `fw_val.coeff[40]` (at most 34 digits), exponent in `fw_val.exp`. Multiplication is decimal-string long multiplication, then a **single** rounding at the 34-digit boundary with a sticky bit (round-half-to-even). Packing converts the low 33 digits to `u256` and emits `sign | combo5 | exp_cont | 110-bit coefficient`, with the exponent reduced by the zero padding so the encoded value is unchanged.

**DPD (FK_DPD)**: coefficient is `uint8_t digits[34]` with `nd` digits, MSD first; multiplication is per-digit with carry. Packing encodes each decimal triplet into 10 DPD bits through the `dpd_encode3/decode3` tables, and startup runs a real pack→unpack round-trip self-check (`[DPD-SELFCHECK] OK`; a `MISMATCH` on stderr means the round-trip failed).

**FK_BIN / FK_X87 / FK_Q128**: the registry row supplies `E`/`M`/`bias`; `bin_from_double`/`bin_mul`/`bin_ulp` work on sign/exponent/mantissa integers with explicit overflow/underflow/normalize/subnormal handling. `q128_mul` forms an exact 224-bit product with `fw_u256_mul` and rounds once (guard + sticky, half-to-even); `x87_mul` and `q128_mul` both avoid `long double`.

**Worker state (ALL mode)**: one parameter block and one result block per worker, copied by value at start; a worker only writes its own block, and the main thread reads them after joining the current format's workers (the next format starts only afterwards), so there are no locks and no shared mutable counters.

## Step modes

| Mode | Flag | Behavior |
|---|---|---|
| x1.02 (default) | `-k 1.02` / `-g x1.02` | Multiply by `factor` each step; `factor<1` walks down; `0`/negative/non-finite rejected |
| Relative ULP | `-g mululp` | Multiply by `1 + 1 ULP` each step |
| Absolute ULP add | `-g addulp` | Add `1 ULP` to the mantissa each step |
| Absolute ULP sub | `-g subulp` | Subtract `1 ULP` from the mantissa each step (descending) |

## Start values

| Start | Flag | Notes |
|---|---|---|
| Default | (none) | Start at `1.0` |
| Numeric / raw | `-a <x>` | Number, scientific/engineering notation, or `0x` raw bit pattern; negatives walk toward `-inf`; NaN/Inf rejected |
| Min normal | `-a min-normal` (`min`) | Smallest **normal** positive number |
| Max finite | `-a max-finite` (`max`) | Largest finite positive number |
| Min subnormal | `-s` / `--subnormal` | Smallest subnormal positive; mutually exclusive with `-a` |

The first positional argument is `delay_ms` (throttle), not the start value.

## Dynamic worker-pool concurrency model

In `-m all`:

1. Parse `--only`; otherwise build the default 13-format chain (DPD32/64/128 and Dec128 omitted).
2. Gather warnings; if the chain includes DPD or Dec128, a level-2 red `[!!!]` confirmation prints and waits up to 10 s for `y`; other keys/timeout return `cancelled`. (This unified confirmation runs in `-m all`.)
3. Print CPU brand (CPUID leaf `0x80000002–4`), logical core count; physical count via `GetLogicalProcessorInformation` on Windows, `0` (skipped) on Linux.
4. Per-format task counts come from `-j` (omitted or `all` = all logical cores, `all` may be mixed; non-positive falls back to 1, values above logical cores capped, empty/malformed exit 2). Total tasks `T = sum(per)`, pool size `P = min(T, logical cores)`; pool thread k binds to `(base+k) % logical_cores` with base 0 by default (hard pinning is the default; `--pin <base>` only shifts the base; Windows `SetThreadAffinityMask`, Linux `pthread_setaffinity_np`, failure degrades to unpinned). `--boost`/`--preset iron` stay rejected in this mode.
5. Scheduling is a **dynamic task queue with no format barrier**: build a format-major task array (each task is one complete single-threaded walk with its own `fw_result`/`fw_progress`), start `P` pool threads, and each loops on `atomic_fetch_add(&next_task, 1)`. A thread claims the next task the moment it finishes, possibly a different format, and never waits for another format or thread. When tasks remain and `--sleep` is non-zero, it sleeps that many ms between tasks.
6. The section header, column header and the "dynamic pool / no format barrier" note print **before** any thread starts; the live block opens with `-- 线程池 P worker · X/T 完成 · 动态领取格式，无格式屏障` followed by one line per pool thread — `[steps] Format wK/P cXX = value elapsed steps/s` (idle threads show format `--`) — height-capped to the terminal (7 rows reserved), and stays off when `stdout` is not a terminal.
7. Once every task has finished the live block is erased and the summary table is printed where it stood: one row per format (aggregated over its tasks: steps, elapsed, rate, exit reason, final value), a `total` row and a wall-clock footnote; `--thread-summary` appends a per-thread table (thread/core/tasks/steps/elapsed/rate/last format/last value).
8. Time display is layered Y/M/D/H/M/S/ms; all layers render as duration grows.10. Loop display: `-l 1` omits `loop=`; `-l N` shows `loop=current/total`; `-l -1` shows `loop=current`.

## BID path

BID (Binary Integer Decimal) stores the decimal coefficient as a binary integer: `uint64_t` for dec32/64, hand-rolled `u256` for dec128. Layout follows IEEE 754-2008: 1 sign bit, combination field, exponent continuation plus coefficient; the top combination bits encode NaN/infinity/finite. Multiplying by 1.02 = coefficient × 102, exponent − 2; normalization divides by 10 and increments exponent while the coefficient exceeds range. dec128 rounding happens exactly once at the 34-digit boundary (sticky bit + ties-to-even), and the exponent field is adjusted by the zero padding so that the payload and the rendered value never disagree.

## DPD path

DPD (Densely Packed Decimal) encodes 3 decimal digits into 10 binary bits. The path is independent of BID: coefficient = `uint8_t digits[34]`, per-digit multiplication. DPD32/64/128 are absent from the default `-m all` chain (pure software, no hardware decimal FPU; roughly 20–30× slower). Inclusion raises a level-2 red confirmation. The declet tables and the pack/unpack self-check live in `src/fw_dpd.c`.

## Pure-software binary formats

**x87** (80-bit): 1 sign, 15 exponent, 64 mantissa bits (including the explicit leading bit); pure integer simulation, no `long double`.

**FP128** (128-bit): 1 sign, 15 exponent, 112 mantissa bits; pure integer simulation with a 224-bit intermediate product; no `__float128` or libquadmath.

These exist to remove compiler-extension dependence: GCC `long double` is 80-bit on x86-64 but 128-bit on ARM; libquadmath is GCC-proprietary. Pure software keeps behavior consistent across GNU targets.

## Safety guards

Hard exits (code `2`, stderr) only on invalid input: zero/negative/non-finite factor, unparseable start, unknown format/flag, `--loop` outside `-1..1000000`, malformed `0x` pattern, conflicting special starts.

Non-fatal warnings gathered and confirmed in `-m all` (level-1 yellow `[!]`, level-2 red `[!!!]`, 10 s `y` gate):

- `-l -1` with `-t 0`: level-1 warning (may peg CPU); a warning, not a rejection.
- `-k < 1e-10`: level-1 warning (very many steps likely).
- Included DPD×3 / Dec128: level-2 red confirmation.

The step counter is `fw_u128` (two 64-bit words with hand-rolled carry, no `__int128`); the driver safety limit is `2^120`, unreachable in ordinary runs. Ctrl+C runs `fw_teardown_on_exit(); _Exit(130)` and stops at once, printing no summary.

## Output formats

- Engineering notation (default), 6 mantissa digits; `-f sci`, `-f full`; `-d`/`--digits` controls decimals (`-1` = full, range `0..100`).
- `--bits hex|bin|off` (`--showbits`) appends the bit pattern in parentheses; `bin` groups sign/exponent/coefficient.
- `--json` emits one machine-readable object (implies quiet); `--dump <file>` applies to single-format mode only: it writes a 256-byte schema v2 fixed header plus per-step records, with a header CRC-32, a payload CRC-32, and explicit payload length/record geometry; `python dump_inspect.py <file>` verifies both CRCs and length. `-m all` walks formats one at a time with differing record widths and does not serialize records; it emits only an empty header stub with flags bit2=empty.
- Bilingual UI via `--lang zh|en` (default `zh`).
- Every single-format run closes with one `TOTAL <n> steps · <reason> · wall <t>` footer (`print_run_summary`, shared by the template driver and the hand-written DPD loop): `-q` keeps only that line, `--dump`/`--dump-events` imply quiet but keep it, `--json` omits it; `-m all` never prints it and still ends with its summary table.

## Dump file format (schema v2, fixed 256 bytes; multi-byte integers little-endian)

Records follow the header at offset `256 .. EOF`. The layout below is what `dump_inspect.py` uses to recompute header CRC, payload CRC, and record geometry.

| Offset | Type | Field | Meaning |
|---|---|---|---|
| 0x00 | char[8] | magic | `"EAFRDT2\0"` |
| 0x08 | u8 | schema_version | fixed 2; 0x09 reserved zero |
| 0x0A | u8 | payload_endian | 0=little (x86 native), 1=big |
| 0x0B | u8 | packed | 0=natural width, 1=tight (e.g. tf32=3B instead of 4B) |
| 0x0C | u32 | flags | bit2 (0x4)=empty (no records, e.g. `-m all` or an aborted run) |
| 0x10 | u32 | header_crc32 | IEEE 802.3 reflected polynomial; this 4-byte slot counts as zero while computing |
| 0x14 | u32 | payload_crc32 | over `[256, 256+payload_bytes)`; compatible with Python `binascii.crc32` |
| 0x18 | u64 | payload_bytes | authoritative payload length in bytes |
| 0x20 | u64 | record_count | payload_bytes/record_size when record_size > 0 |
| 0x28 | u32 | record_size | authoritative bytes per record; tight width under packed |
| 0x2C | u8 | format_id | 0..16 per the format table |
| 0x2D | u8 | step_mode | 0=x1.02, 1=mululp, 2=addulp, 3=subulp |
| 0x2E | u8 | start_kind | 0=numeric default, 1=subnormal, 2=min-normal, 3=max-finite |
| 0x2F | u8 | reason | 0 overflow, 1 underflow, 2 identity, 3 safety, 4 timeout, 5 nan, 6 fixed (`--steps` cap), 0xFF=unknown/not run |
| 0x30 | f64 | start_value | IEEE binary64 start value |
| 0x38 | f64 | factor | IEEE binary64 step factor |
| 0x40 | i64 | timestamp_unix_s | Unix seconds (UTC) |
| 0x48 | u64 | elapsed_us | wall-clock microseconds of the run |
| 0x50 | u32 | timeout_sec | timeout limit in seconds (0=unlimited) |
| 0x54 | i32 | loop_count | repetitions (-1=infinite) |
| 0x58 | f64 | delay_ms | per-step throttle milliseconds |
| 0x60 | char[32] | format_name | NUL-padded, max 31 chars |
| 0x80 | char[32] | tool_version | e.g. `v1.0.7` |
| 0xA0..0xFF | bytes | reserved | reserved zero padding |

`dump_inspect.py` exit codes: `0`=header/payload CRC, file size, and record geometry all consistent; `1`=readable but a CRC mismatches, or file size / `record_count×record_size` disagrees with payload_bytes; `2`=not v2 (too short, bad magic, legacy v1 layout); `3`=cannot open/parse. The legacy v1 layout (`0xC0` DPD factor bits, `0xE0` payload CRC, `0xE8` ad-hoc CPU hash) is no longer parsed; old samples are reported as unsupported instead of crashing.

**Raw-stream mode `--dump-raw` / `--dump-no-header`** (a modifier for `--dump`; two equivalent aliases): the 256-byte header above is omitted — no header reserve/write, no CRC, no length alignment; the file receives a continuous raw bit stream appended from offset 0. No u128 step prefix is stored (the step count still feeds the terminal display and `--json`). Record width still follows `--dump-packed` and byte order still follows `--dump-endian`. Single format only; `-m all` (mixed interleaved widths) is unsupported and closes/deletes the output file. The stream has no magic and no length, so `dump_inspect.py` does not recognize it (exit code 2, treated as non-v2); parse externally by fixed record width or hex dump.

## Build

```bash
# CMake (Release default, -Wall -Wextra, output ea-FRDT; CMake 3.20+)
cmake -B build
cmake --build build -j

# Linux direct
cc -std=c23 -O2 -Wall -Wextra -pthread -Iinclude \
   src/main.c src/fw_num.c src/fw_str.c src/fw_globals.c src/fw_bin.c \
   src/fw_dec.c src/fw_dpd.c src/fw_fmt.c src/fw_walk.c src/fw_dump.c \
   src/fw_cui.c src/fw_plat.c -o ea-FRDT

# Windows MSYS2 clang64 release (recommended; thin LTO, section GC, static)
C:\msys64\clang64\bin\clang.exe -std=c23 -Oz -flto=thin \
    -ffunction-sections -fdata-sections -Wl,--gc-sections -static \
    -Iinclude src/*.c -lwinmm -o ea-FRDT
```

Requires C23 (GCC 13+ or Clang 16+); `CMakeLists.txt` aborts with `FATAL_ERROR` on MSVC, and every public header keeps `#if defined(_WIN32) && !defined(__MINGW32__) #error ...`, which rejects both MSVC cl.exe and LLVM's `x86_64-pc-windows-msvc` clang. No third-party dependencies (no libquadmath/Boost/Eigen) and no C++ runtime. CI (GitHub Actions) runs three jobs: Ubuntu GCC, Ubuntu Clang, and Windows MSYS2 clang64 (Ninja + `clang`, no MSVC generator); the Linux and Windows jobs additionally install the library into a scratch prefix, build `examples/` against it with `find_package(eafrdt)` and run the consumer. No `-Werror` (warnings do not fail the job).

## Known limitations

- `fw_u256` implements what the engines need (multiply, shift, add-at, div10, compare, decimal conversion) and nothing else; there is no general 256-bit division.
- DPD declet chaining uses a fixed-length symmetric pack/unpack sub-unit with a real pack→unpack self-check.
- The tree uses no `__int128` anywhere: the step counter, the x87/fp128 112×112 mantissa products and the dec128 coefficient packing all run through the hand-rolled u128/u256 in `src/fw_num.c`. x87 stores one 64-bit mantissa word plus a small integer exponent, no `long double`.
- `eafrdt_walk` serialises concurrent callers internally, so two walks never run in parallel inside one process; the CLI's ALL mode uses its own per-format worker scheduling instead of the ABI.
- No MSVC, no GPU offload, no WebAssembly target.
- Physical core count on Linux returns `0` (display skipped); Windows uses `GetLogicalProcessorInformation`.
