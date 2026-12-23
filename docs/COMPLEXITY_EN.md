# COMPLEXITY — Per-Step Cost Across the 17 Formats

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.

> Scope: ea-FRDT v1.0.7, C23, GCC/Clang targets (MSVC rejected at configure time).

## 1. What "cost" means here

One **step** is one call to `fw_val_step` (single driver, `src/fw_walk.c`): multiply the current value by the factor, or advance/retreat one ULP, then classify the result (NaN / inf / zero / unchanged / overflow / underflow). Every arithmetic operation inside that call is integer-only — sign, exponent and significand are integers, and no `float`, `double` or `long double` participates.

Two different questions must be kept apart:

- **step count** — how many steps a format survives (a mathematical property of its dynamic range and precision);
- **per-step cost** — how long one step takes (an implementation property).

dec128 needs 714,521 steps to overflow at factor 1.02 while fp4 needs 16. That says nothing about speed; fp4's single step is not 44,000× cheaper.

## 2. Measured per-step cost

Method: ten formats with `ea-FRDT 0 -m <fmt> -k 1.000001 --steps 500000 -q --json`; f16/bf16/tf32 with `-g addulp --steps 500000`, because any factor below 2^-11 rounds to 1.0 in their precision and the default walk stops early. One format per process, `elapsed_ms` taken from the JSON, ns/step = elapsed / steps, **median of five runs**. Machine: Intel i7-6700 (4C/8T, 3.4 GHz), Windows 10, hand build `clang 23.1.3 -std=c23 -O2` (twelve C translation units). Run-to-run spread on this box is roughly ±10%; compare the columns, not the last digit.

| Format | ns/step | costX (f32 = 1) | Engine |
|---|---|---|---|
| tf32 | 86.1 | 0.72 | `bin_mul` (`addulp`) |
| f16 | 90.8 | 0.76 | `bin_mul` (`addulp`) |
| x87 | 100.0 | 0.84 | `x87_mul` |
| bf16 | 101.1 | 0.85 | `bin_mul` (`addulp`) |
| f32 | 119.6 | **1.00** | `bin_mul` |
| f64 | 137.2 | 1.15 | `bin_mul` |
| fp128 | 157.0 | 1.31 | `q128_mul` |
| dec32 | 173.4 | 1.45 | `dec_mul` |
| dec64 | 345.6 | 2.89 | `dec_mul` |
| dpd32 | 621.1 | 5.19 | `dpd_mul` |
| dpd128 | 689.8 | 5.77 | `dpd_mul` |
| dpd64 | 719.0 | 6.01 | `dpd_mul` |
| dec128 | 847.2 | 7.08 | `bigdec_mul` |

**Why fp4/fp6/fp8-e4m3/fp8-e5m2 are missing**: no mode gives them a long walk. At factor 1.02 they stop after 16 identity steps, and one-ULP stepping overflows them in 6 (fp4), 20 (fp6), 72 (fp8-e4m3) and 68 (fp8-e5m2) steps — far too few for a per-step cost. They share the same `fw_val_step` → `bin_mul` path as f16/tf32 and differ only in the `E/M/bias` constants of the registry row, so their per-step cost sits in that tier; in a full `-m all` chain they finish in microseconds and contribute nothing to wall time.

Two facts worth noting:

- **x87 is not slower than f32.** Its step is one 64×64→128 integer product (`fw_u128_mul64`, four 32-bit partial products) plus a normalize loop; there is no rounding to a short precision and no subnormal search, so it can undercut the binary16–binary64 path.
- **dec128 is ~1.2× dpd128, not 10×.** A 34-digit decimal-string schoolbook multiply over at most 34×34 digit products is bounded work with no allocation; the old C++ string/`vector` version was two orders of magnitude slower.

## 3. Constant tiers

| Tier | Formats | Structural reason |
|---|---|---|
| 0.7–1.2× | tf32, f16, x87, bf16, f32, f64 | one machine-word mantissa multiply + shift/round |
| 1.3–1.5× | fp128, dec32 | 2-word mantissa product (`fw_u256_mul` / `fw_u128_mul64`) or a 128-bit decimal product |
| 2.9× | dec64 | same 128-bit product plus a longer digit-count normalize loop |
| 5–6× | dpd32/64/128 | per-digit decimal array multiply, `uint8_t digits[34]`, digit-by-digit carry |
| 7× | dec128 | decimal-string long multiplication (up to 34×34 digit products) + 33-digit → `u256` packing on output |

The spread from cheapest to heaviest format is **under one order of magnitude** (0.72× to 7.08×). The 200× gap quoted for the old C++ tree came from heap-allocated `std::string` / `std::vector<int>` in the dec128 and DPD paths; the C tree has no heap in the step path at all.

## 4. Single-step structure per engine

### 4.1 FK_BIN — fp4, fp6, fp8-e4m3, fp8-e5m2, f16, bf16, tf32, f32, f64

`bin_mul` (`src/fw_bin.c`): the significand is a `uint64_t` with the implicit bit made explicit; one integer multiply, then

```
shift the product back to M+1 bits, inspect the guard bit and the sticky bits,
round half-to-even, renormalize (shift + exponent adjust),
test emax / emin, produce inf or a subnormal
```

Everything is a constant number of 64-bit integer operations: **O(1), no memory beyond the value itself**. The registry row supplies `E`, `M`, `bias`, so one function serves ten formats.

### 4.2 FK_X87 — `x87_mul`

64-bit explicit significand, 15-bit exponent. One `fw_u128_mul64(a.man, b.man)` (four 32-bit partial products, carry folded by two overflow tests), take the high word, round on the low bits, adjust the exponent, test Emax/Emin. **O(1)**.

### 4.3 FK_Q128 — `q128_mul` (binary128)

112-bit significands mean a 224-bit product: `fw_u256_mul` does the 4×4-limb schoolbook (16 partial products with explicit carry propagation through `u256_add_at`), then a single round: locate the leading bit (`fw_u256_bit_length`), shift to 113 bits, sticky = OR of the discarded bits, half-to-even, and a carry out of the rounding may bump the exponent. **O(1)** with a 16-product constant.

### 4.4 FK_DEC — `dec_mul` (dec32/dec64)

Coefficient in `fw_val.man` (`uint64_t`), exponent in `fw_val.exp`. One exact 128-bit product via `fw_u128_mul64`, then `dec_round` reduces it back to the format's digit count with a **single** half-to-even rounding (guard + sticky), dividing by 10 with a short division and incrementing the exponent. **O(1)**; cost grows with the digit limit (7 vs 16 digits), which is why dec64 is ~1.6× dec32.

### 4.5 FK_BIGDEC — `bigdec_mul` (dec128)

Coefficient is a NUL-terminated decimal string of at most 34 digits in `fw_val.coeff[40]`, exponent in `fw_val.exp`. `dec_str_mul` performs textbook decimal long multiplication into a stack buffer: `n·m ≤ 34×34 = 1156` digit multiply-adds plus carry. Then one rounding at the 34-digit boundary with a sticky computed from the remaining digits, and exponent adjustment. **O(n·m) with n,m ≤ 34**, i.e. a bounded constant; no allocation, no `substr`, no string compare in the loop (`bigdec_equal` compares length first, then bytes).

Packing (only for `--dump` and bit display, never per step) converts the low 33 digits to `u256` through `fw_u256_mul_small` chains and emits `sign | combo5 | exponent continuation | 110-bit coefficient`.

### 4.6 FK_DPD — `dpd_mul` (dpd32/64/128)

Coefficient is `uint8_t digits[34]` with `nd` digits (MSD first). The step multiplies by the factor's integer ratio `(num, k)`:

```
for each digit from the least significant end: t = d*num + carry; digit = t % 10; carry = t / 10
then drop k trailing digits and round on the most significant dropped one
```

That is a linear pass over ≤ 34 digits, **O(n)** with a very small constant, but three decimal digits need three separate operations where BID handles them as one binary multiply — hence the 3–4× gap against dec32/dec64 at the same width.

### 4.7 Shared driver — `fw_walk.c`

Per step, in addition to the arithmetic: one NaN test, one inf test, one zero test, one equality test against the previous value (`fw_val_equal`, fixed-size comparison), a `2^120` counter check (`fw_u128_bit_length`), an optional fixed-step check, and a clock read. In quiet mode the value is rendered only every 256 steps (`FW_SLOW_UPDATE`); in `-m all` the progress mirror is disabled entirely, so no rendering happens in the hot path.

## 5. Memory behaviour

- The whole step path is **allocation-free**: no `malloc`/`calloc` in `fw_bin.c`, `fw_dec.c`, `fw_dpd.c`, `fw_walk.c`, `fw_num.c`, `fw_fmt.c`. Heap use is confined to `main.c` (worker arrays) and `fw_str.c` (the string builder used for rendering).
- Values live in `fw_val`, a 112-byte struct that carries every family's representation side by side (`man`, `lo`, `coeff[40]`, `digits[34]`, `nd`) with a `kind` tag; a step touches at most two cache lines, and there is nothing to allocate or free.
- No `__int128` anywhere: 64×64→128, 128×128→256 and 112×112→224 products all go through `fw_u128` / `fw_u256` in `src/fw_num.c`.
- That is why the measured tiers are flat: cost is instruction-bound, not allocator- or locality-bound.

## 6. Concurrency

- `-m all` executes **format tasks**: each format is split into `-j` single-threaded walk tasks (default ALL = all logical cores), queued in format order, and claimed atomically by `min(total tasks, logical cores)` pool threads. A thread runs one task at a time and claims the next when done, never waiting for other formats (no format barrier); wall clock is close to total task time divided by cores, with long and short formats interleaved naturally.
- Each task owns its own `fw_result`/`fw_progress`; pool threads share only an atomic claim counter. Cross-thread emissions sampled by `fw_rate_push` are protected by an atomic spin lock in `fw_globals.c` (concurrent `--sample-window` no longer corrupts the heap).
- Thread creation costs ~0.17 ms per worker, measurable when a format's whole walk is 16 steps: 25,000 loop passes of fp4 spend 4.6 s, almost all of it thread setup. That is a property of the harness, not the format; do not use `-l` on microsecond formats.
- ALL mode rejects `--boost`, `--preset iron` and `--dump-events` (single-format only), accepts `--sleep <system|ms>` (inter-task pause, numeric clamped to 10..1000 ms), `--thread-summary` (per-thread summary table / JSON `threads`) and `--pin` (hard-pinned by default: pool thread k takes `(base+k) % logical cores`, base 0 unless `--pin <base>` shifts it), and rejects `-l -1` (no monitor loop to interrupt). `-l N` repeats the chain N times in format order and the per-format rows sum the steps of all passes.

## 7. What the numbers do **not** say

- They are not a benchmark of compiler floating-point throughput; nothing here uses the FPU.
- They are not portable constants: absolute ns/step varies with microarchitecture, and with clock resolution for very short walks. The ordering (binary < decimal BID < DPD < dec128) is structural and does transfer.
- Step counts are baseline-dependent: `--steps` or a tiny factor truncates the walk before the native overflow, and the per-step average then includes the truncated tail.

## 8. Source index

| Concern | Location |
|---|---|
| Stepping schedule, termination reasons, quiet-mode render cadence | `src/fw_walk.c` |
| Registry rows (`E/M/bias/sig/emax/dbias`), family dispatch | `src/fw_fmt.c`, `include/fw_fmt.h` |
| binary16…binary64, x87, binary128 arithmetic | `src/fw_bin.c` |
| dec32/dec64 (`dec_mul`), dec128 (`bigdec_mul`) | `src/fw_dec.c` |
| DPD declets and digit array (`dpd_mul`) | `src/fw_dpd.c` |
| u128/u256 layer | `src/fw_num.c`, declared in `include/fw.h` |
| ALL-mode workers, `-j`/`-l` | `src/main.c` (`run_all`) |
| Clock, cores, threads | `src/fw_plat.c`, `include/fw_plat.h` |
