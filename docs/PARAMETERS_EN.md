# Command-Line Parameter Reference

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.


This document lists every command-line parameter of `ea-FRDT`, its default value, and valid ranges — verbatim from the source.

## Positional

| Argument | Default | Description |
|---|---|---|
| `delay_ms` | single format: omitted → one stderr error, exit `2` (no help-page reprint); `-m all`: `10` | Per-step delay in milliseconds, parsed as a floating value (e.g. `0`, `0.5`, `0.01`). `0` = unlimited speed. Negative values are clamped to `0`. **This is the throttle, not the start value; the start value uses `-a`.** Implemented as a wait against an absolute deadline (`fw_sleep_ms`): a high-resolution waitable timer on Windows (`CREATE_WAITABLE_TIMER_HIGH_RESOLUTION`, degrading to a plain timer and then to `Sleep`), `clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME)` on POSIX, with the last ~1.2 ms spent in a `YieldProcessor()` spin. Measured: `1` ≈ 1.002 ms, `10` ≈ 10.008 ms — no more `Sleep(1)` landing at 1.4–2.5 ms. |

## Help

| Flag | Short | Description |
|---|---|---|
| `--help` | `-h` | Show bilingual help and exit. |

## Start and stepping

| Flag | Short | Default | Valid range | Description |
|---|---|---|---|---|
| `--start <x>` | `-a` | `1.0` | finite number, negatives, scientific (`1e-3`), engineering, hex Raw (`0x3F800000`), keywords `min-normal`/`min`, `max-finite`/`max` | Walk start value. Cannot be NaN/Inf. Mutually exclusive with `-s` and with another numeric `-a`. |
| `--subnormal` | `-s` | off | no value | Start from the format's minimum subnormal and walk upward. Mutually exclusive with `-a`. |
| `--factor <r>` | `-k` | `1.02` | positive, non-zero, non-NaN, non-Inf; scientific notation accepted; `r < 1e-10` raises a level-1 warning | Per-step multiplier. `>1` walks to +inf, `0<r<1` walks down to 0. |
| `--step <s>` | `-g` | `x1.02` | `x1.02` (alias `x102`) / `mululp` / `addulp` / `subulp` | Step mode. `x1.02` = multiply by factor; `mululp` = multiply by `(1+1ULP)`; `addulp` = add `1ULP`; `subulp` = subtract `1ULP`. (`mululp-down` was removed.) |

## Floating-point format

| Flag | Short | Default | Description |
|---|---|---|---|
| `--mode <m>` | `-m` | `f32` | Select floating-point format. See the list below. `all` = dynamic worker-pool mode: default 13-format chain (DPD32/DPD64/DPD128 and Dec128[BID] omitted; add via `--only`); each worker thread runs one format task at a time and immediately claims the next when done, never waiting for other formats (no format barrier). |

### Full list of 17 formats

| Mode value | Display name | Category | Width | Notes |
|---|---|---|---|---|
| `f16` / `fp16` | FP16 | `FK_BIN` | 16 | IEEE 754 half precision, integer simulation |
| `f32` / `fp32` | FP32 | `FK_BIN` | 32 | IEEE 754 single (default), integer simulation |
| `f64` / `fp64` | FP64 | `FK_BIN` | 64 | IEEE 754 double, integer simulation |
| `fp4` | FP4(E2M1) | Hand-rolled bit | 4 | 2 exp bits + 1 mantissa bit |
| `fp6` | FP6(E3M2) | Hand-rolled bit | 6 | 3 exp bits + 2 mantissa bits |
| `fp8` / `fp8-e4m3` | FP8(E4M3) | Hand-rolled bit | 8 | 4 exp bits + 3 mantissa bits |
| `fp8-e5m2` | FP8(E5M2) | Hand-rolled bit | 8 | 5 exp bits + 2 mantissa bits |
| `bf16` | BF16(E8M7) | Hand-rolled bit | 16 | Brain Float, 8 exp + 7 mantissa |
| `tf32` | TF32(E8M10) | Hand-rolled bit | 19 | TensorFloat-32, 8 exp + 10 mantissa |
| `x87` | x87 | Pure software | 80 | x87 extended 80-bit emulation (no `long double`) |
| `fp128` | FP128 | Pure software | 128 | Full 112-bit mantissa emulation (no libquadmath) |
| `dec32` / `decimal32` | Decimal32[BID] | Decimal BID | 32 | 7 significant digits |
| `dec64` / `decimal64` | Decimal64[BID] | Decimal BID | 64 | 16 significant digits |
| `dec128` / `decimal128` | Decimal128[BID] | Decimal BID | 128 | 34 significant digits, hand-rolled `fw_u256` |
| `dpd32` / `dpd-dec32` | DPD32[DPD] | Decimal DPD | 32 | 7 significant digits, densely packed |
| `dpd64` / `dpd-dec64` | DPD64[DPD] | Decimal DPD | 64 | 16 significant digits |
| `dpd128` / `dpd-dec128` | DPD128[DPD] | Decimal DPD | 128 | 34 significant digits |

## Display and output

| Flag | Short | Default | Values | Description |
|---|---|---|---|---|
| `--fmt <f>` | `-f` | `eng` | `eng` / `sci` / `full` | Number display format. `eng` = engineering; `sci` = scientific; `full` = full decimal expansion. |
| `--digits <n>` | `-d` | `6` | `-1` or `0~100` | Mantissa decimals in sci/eng. `-1` = full precision. |
| `--bits <m>` | `--showbits` | `off` | `hex` / `bin` / `off` (or `none`) | Append raw bit pattern in parentheses after the value. `hex` = hexadecimal; `bin` = binary grouped into sign/exponent/coefficient fields. |
| `--quiet` | `-q` | off | no value | Suppress live per-step and finish lines for the single-format engine; the result is still captured into `RunResult`, and one `TOTAL <n> steps · <reason> · wall <t>` footer is printed on exit (never under `--json`). `--dump`/`--dump-events` imply quiet and keep that footer. |
| `--json` | none | off | no value | Machine-readable JSON. Auto-enables quiet. One object per run (format/steps/elapsed/steps_per_sec/reason/final_value/params/system/timestamp). Under `-m all` the object is `mode=all` and adds `formats[]` next to `total_steps`/`overall_rate`/`workers[]`: per-format `steps`, `reason`, `elapsed_min_ms`/`elapsed_max_ms`, `steps_consistent` (same across workers) and `start_is_fixed_point`. |
| `--dump <file>` | none | off | file path | `wb+` binary log, **single-format mode only**: fixed 256-byte schema v2 header (`0x10` header CRC-32, `0x14` payload CRC-32, `0x18` payload bytes, `0x20` record count, `0x28` record size) followed by records at `256..EOF`; run `python dump_inspect.py <file>` to recompute both CRCs and the `count×size=payload_bytes` geometry. `-m all` writes no records, only a flags bit2=empty stub. Auto-enables quiet. Full layout in `IMPLEMENTATION_EN.md`. |
| `--dump-packed` | none | off | no value | Compact record width (e.g. tf32 = 3 B instead of 4 B); single-format `--dump` only; width stored at `0x28`. |
| `--dump-endian <e>` | none | `little` | `little` (aliases `le`/`cpu`) / `big` (alias `be`) | Record byte order; default little-endian, `big` flips bytes before writing; value stored at `0x0A`. Single-format `--dump` only. |
| `--dump-raw` / `--dump-no-header` | none | off | no value | Modifier for `--dump` (two equivalent aliases): omit the 256-byte v2 header and write a continuous raw bit stream from offset 0 (no u128 step prefix, no CRC/length/parameter fields); single format only; record width follows `--dump-packed` and byte order follows `--dump-endian`; unsupported in `-m all`, where the output file is discarded. The stream has no magic, so `dump_inspect.py` does not validate it; use a hex viewer or parse externally by record width. |
| `--compare <file>` | none | off | file path | Read-only single-format baseline anchor: locates the last record with `"format":"<token>"` and compares the deterministic steps (decimal string) and exit reason; mismatches print `[compare] ... MISMATCH ...` on `stderr` only and the exit code is unchanged; the single-format JSON adds a `baseline_compare` object. Does not alter the run and never writes the compared file. |
| `--dump-events <file>` | none | off | file path | Single-format JSONL event trace: first `start` line, final `exit` line (reason / steps / escaped value / elapsed_ms); opening it implies quiet; rejected in `-m all` (exit 2). Default off; the deterministic step baseline is unaffected. |
| `--lang <zh\|en>` | `-lang` / `--language` | `zh` | `zh` / `en` | UI language. Help, errors, warnings, and summary follow. |

### Breaking change: `cpp_std` → `c_std`

The `system` block of both the single-format and the `-m all` JSON used to report `"cpp_std"`. In the C23 tree the key is `"c_std":"c23"` and `cpp_std` is simply absent — no alias is emitted. Scripts that read `cpp_std` must switch to `c_std`; nothing else in the object layout changed. The same block also carries `hardware_threads`, `physical_threads`, `hires_timer`, `affinity`, `compiler` and `cpu`. `compiler` is a `<name> <version>` string such as `Clang 23.1.3` or `GCC 16.2.0`: a CMake build injects `CMAKE_C_COMPILER_ID` plus version, a hand build derives the same shape from `__clang__` / `__GNUC__`.

## Format-serial mode (-m all)

| Flag | Short | Default | Description |
|---|---|---|---|
| `--jobs <spec>` | `-j` | `ALL` (all logical-core copies per format) | Task copies per chain format, matched by position to the 1st, 2nd, 3rd… format: omitted or `all` (case-insensitive) = all logical cores; each entry is a count or inclusive range `a-b` (`-j 1-4` equals `1,2,3,4`; mixed forms like `1-3,2`, `all,2` work); a short spec carries its last entry to the remaining formats (`-j 4` = four copies each; `-j 1-4` = 1/2/3/4 then 4); value `0` becomes 1; negative values, empty specs, descending/truncated specs (`4-1`, `1-`) and trailing invalid tokens exit 2; values above logical cores are capped. Tasks enter one format-major queue; pool size is `min(total_tasks, logical_cores)`; each thread finishes one format task and immediately claims the next without waiting for other formats or threads; hard-pinned by default: pool thread k binds to logical core `(base+k) % logical_cores`, base 0 unless `--pin <core>` shifts it. |
| `--thread-summary` | `--threads-summary` / `--show-threads` / `--per-thread` | off | Append a per-thread table after the format table (thread/core/tasks/steps/elapsed/rate/last format/last value); `--json` appends a `threads` array. `-m all` only; single-format use exits 2. |
| `--sleep <v>` | `--sleep-ms` / `--process-sleep` | `system` (JSON `process_sleep_ms=0`) | Inter-task process pause: `system`/`auto`/`default` = OS scheduling with no extra pause; numeric ms clamped to 10..1000 ms (below 10 → 10, above 1000 → 1000); negative/non-numeric exits 2; `-m all` only, single-format use exits 2. |
| `--only <list>` | `--modes` | default chain = 13 of 17 (DPD32/64/128 and Dec128 omitted) | Comma-separated format subset, e.g. `--only fp32,fp64,dec64,dec128,dpd64`; duplicate names/aliases are deduplicated; empty value, trailing comma and unknown names exit `2`. |
| `--refresh <ms>` | `-r` | single mode `0` (every step); `-m all` `1000` when unspecified | Monitor refresh interval in ms. `0` = refresh every step (`-m all` falls back to 1000). Negative clamped to `0`. |

## Control

| Flag | Short | Default | Values | Description |
|---|---|---|---|---|
| `--timeout <s>` | `-t` | `0` | non-negative integer seconds | Timeout stop. `0` = run until overflow/underflow/other reason. Negative clamped to `0`. |
| `--loop <n>` | `-l` | `1` | `-1` = infinite; `1` = single pass (default); `>1` = repeat N times; max `1000000`; `0` treated as `1`; values `< -1` rejected | Loop count. In `-m all`, `-l -1` is rejected (exit 2) because the mode has no monitor loop to interrupt; `-l N` repeats the whole task queue N times. |
| `--steps <n>` | none | `0` | `0` or `1..1,000,000,000` non-negative integer | Fixed-step cap: stop after exactly N steps; JSON reports `reason=fixed`, human text and the `TOTAL` footer print `fixed-steps`; complementary to the wall-clock `-t`; `0` = disabled (default; natural termination unchanged); non-integers or trailing garbage exit 2. Applies to all 17 formats, DPD32/64/128 included. |
| `--self-test` | none | off | no value | Before any stress run, executes pure-logic checks (CRC-32/IEEE known vectors, DPD `encode3/decode3` 0..999 round-trip, BID codec bit-width and sign/exponent metadata, hex parsing, control-character sanitization), prints `CHECKS=n FAILS=n`, then exits without stressing. |
| `--pin <core>` | none | off | `0..logical-cores-1` | Bind a thread to one logical core. Single format: the calling thread (not pinned by default). `-m all`: **hard-pinned by default** — pool thread k uses `(core+k) % logical_cores`, where `core` is the base and defaults to 0 when the flag is omitted; an explicit value shifts the base, and a negative or out-of-range core is an error (exit 2). `SetThreadAffinityMask` on Windows, `pthread_setaffinity_np` on Linux; a failed bind degrades silently (the live block's core column gets a `*`) and the full mask is restored on exit. |
| `--boost` | none | off | no value | Single format only: raise this thread's scheduling priority; rejected in `-m all` (exit 2); restored to normal priority on exit; no-op where the platform lacks a priority API. Default: not boosted. |
| `--priority <level>` (aliases `--prio` / `--process-priority`) | none | `normal` (inherited priority left untouched unless passed) | `low` / `below-normal` / `normal` / `above-normal` / `high` / `realtime` (case-insensitive; aliases `idle` / `below` / `above` / `rt`) | Process-wide priority (unlike `--boost`, which only raises the calling thread). Windows: `SetPriorityClass` → Idle / BelowNormal / Normal / AboveNormal / High / Realtime; POSIX: `setpriority` nice 19 / 10 / 0 / -5 / -10, realtime uses `SCHED_RR` priority 1. Works in single-format, `-m all`, `--pairwise` and `--probe`; `high` / `realtime` print a red `[!!!]` warning on stderr (possible system instability/unresponsiveness), a failed OS call prints a yellow warning and continues at the current priority, and an unknown level or missing value exits 2. |
| `--max-seconds <s>` | none | `0` | non-negative integer seconds | Wall-clock hard cap independent of `-t`; on expiry it still exits with the existing `reason=timeout` (no new exit-reason enum); the smallest positive cap among `-t` and this one wins; `0` = disabled; negatives clamp to `0`; invalid values exit 2. |
| `--preset iron` (alias `--iron`) | none | `default` | `iron` (the only preset today) | Single format only: enables `--boost`; when no explicit `--max-seconds` is given, applies a 60 s wall-clock cap; it never auto-pins; it reads no temperature sensor and performs no automatic throttling — it only prints a `[iron]` advisory on stderr (boost on, wall cap set, not pinned, no temperature readout/auto-throttle, supply adequate cooling); rejected in `-m all` (exit 2). Single-format JSON `params` records `preset` (`iron`/`default`) and `max_seconds`. |
| `--pairwise <A,B>` (alias `--crosscheck`) | none | off | whitelisted pair | Standalone same-start compare (does not run the natural-termination chain and does not move the step baseline); minimal whitelist `dec32,dpd32` / `dec64,dpd64` / `f32,tf32`, order-insensitive; both formats run from the same start/factor and are compared on steps and reason, printing `MATCH` / `DIFF`; mutually exclusive with `-m all`, `--loop`, `--only`, `-j`, `--steps`, `--dump`, `--pin`, `--boost`, `--dump-events` (exit 2); `--json` emits `mode=pairwise`, `match`, `engines[]`. |
| `--sample-window <ms>` | none | `0` | non-negative integer milliseconds | Quiet/JSON path only: collect per-wall-clock-window steps/s segments and, on exit, report `window_ms`, `samples`, `min`, `avg`, `p95`, `max` in the JSON `throughput` object; `0` = disabled, in which case the default JSON omits this block and the natural-termination behavior and step baseline are unchanged; invalid values exit 2. No histogram. |
| `--probe boundaries` | none | off | no value (only target today) | Standalone fixed-32-step batch probe covering 8 quick formats × 4 starts (`default` / `min-normal` / `max-finite` / `subnormal`); per cell records steps / reason / elapsed_ms / value_ok; it never runs the natural-termination chain and does not change the 17-format deterministic step baseline; mutually exclusive with `-m all`, `--steps`, `--dump`, `--pin`, `--boost`, `--dump-events`, `--pairwise`, `--sample-window` (exit 2); `--json` emits `mode=probe`, `target=boundaries`, `cells[]` (8×4=32). |

## Exit codes

| Code | Meaning |
|---|---|
| `0` | Normal end (any driver reason) |
| `130` | Ctrl+C (the SIGINT handler restores console state, then `_Exit(130)`; no summary, no result record) |
| `1` | Slow-format confirmation declined or timed out after 10 s (`cancelled`), no result produced |
| `2` | Argument error (parse failure, mutual-exclusion conflict, out-of-range, unknown format/flag; missing positional `delay_ms` included) |

## Safety guards and warnings

Hard exits (`2`) on stderr for invalid input only:

- Unknown format/flag, unparseable start or factor, `0`/negative/non-finite factor, special starts conflicting (`-a` vs `-s`, two named/numeric starts), out-of-range `--digits`, `--loop` `< -1` or `> 1000000`.
- Missing positional `delay_ms`: one stderr line, exit `2`, no help-page reprint; a rejected run never emits a JSON record (stdout stays empty under `--json`).
- Malformed `0x` raw pattern; hex accepts at most 32 characters (covers 128-bit floats).

Non-fatal warnings (`-m all` gathers and confirms them: level-1 yellow `[!]`, level-2 red `[!!!]`, press `y` within 10 s or auto-cancel as `cancelled`; single-format runs print the same warnings straight to stderr without an interactive gate):

- `-l -1` together with `-t 0`: level-1 yellow warning (may peg CPU at 100%).
- `-k < 1e-10`: level-1 yellow warning (walk may need very many steps).
- DPD32/DPD64/DPD128 included: level-2 red warning (pure software decimal-array arithmetic, roughly 20–30× slower, weak CPUs stay loaded longer).
- Dec128[BID] included: level-2 red warning (`fw_u256` schoolbook coefficient multiply every step, slower still).

Error messages pass through `sanitize()`, stripping ANSI escapes and C0 control characters to prevent terminal injection.

## Quick examples

```
ea-FRDT 0                                # f32 from 1.0 x1.02
ea-FRDT 0 -a 100 -k 1.1                  # start at 100, x1.1
ea-FRDT 0 -a 0x3F800000 -m f32          # raw bit start
ea-FRDT 0 -a max-finite -k 0.5           # max value descending to 0
ea-FRDT 0 -m fp32 -s                    # minimum subnormal start
ea-FRDT 0 -m fp4 -g addulp              # enumerate upward
ea-FRDT 0 -m all --only fp32,dec128 -j 0,2 -q
ea-FRDT 0 -m all -l 3 -t 10              # loop 3x, max 10s each
ea-FRDT 0 -m f32 --bits hex             # hex bits in parentheses
ea-FRDT 0 -m f32 --json                  # JSON for scripts
ea-FRDT 0 -m f64 --dump walk.bin          # single-format dump: v2 header (header+payload dual CRC-32, explicit length/geometry)
```
