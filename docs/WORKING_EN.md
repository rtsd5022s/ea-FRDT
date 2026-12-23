# How It Works

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.

## 1. The Problem

IEEE 754 formats are specified as bit patterns plus rounding rules, but neither the standard nor most tools tell you **where a representation breaks down**. Start from 1.0, multiply by 1.02 repeatedly, and one of four things eventually happens:

- the value overflows to infinity;
- it underflows to zero;
- it stops changing (the factor is smaller than one ULP);
- the 2^120 safety counter trips.

ea-FRDT reports the exact step at which that happens, the bit pattern at that moment, and how many operations were performed. It does not report GFLOPS; it answers "at which step, in what bit pattern, does this format collapse".

## 2. One Value Type, One Driver

Every format's value lives in `fw_val` (112 bytes):

```c
typedef struct {
    uint32_t kind, sign, inf;
    int32_t  exp;          /* binary exponent, or decimal exponent */
    uint64_t man;          /* mantissa / x87 significand / dec32-64 coefficient */
    uint64_t lo;           /* q128 low 48 bits of the 113-bit significand */
    char     coeff[40];    /* dec128 decimal digits, NUL-terminated */
    uint8_t  digits[34];   /* DPD digits, MSB first */
    uint8_t  nd;           /* DPD digit count */
} fw_val;
```

All families share this one struct rather than a union: it costs 112 bytes per value and removes every "which member is live" question from the engines. Copies are by value; nothing is heap-allocated.

The single driver is `fw_walk_format` in `src/fw_walk.c`. One call runs a complete walk:

```
cur = start
loop:
  nxt = fw_val_step(fmt, cur, fac, step_mode)
  steps++
  nan? -> nan | inf? -> overflow | zero (and cur nonzero)? -> underflow
  equal to cur? -> identity streak, abort at FW_IDENT_LIMIT
  steps >= 2^120? -> safety | fixed-step cap reached? -> fixed
  write dump record; every FW_SLOW_UPDATE (256) steps render the value; clock/cap/delay
```

`fw_val_step` dispatches on the registry row's `kind` to `bin_mul` / `x87_mul` / `q128_mul` / `dec_mul` / `bigdec_mul` / `dpd_mul`. ULP modes go through the matching `*_ulp` primitive. There are no function pointers, no lambdas and no type erasure on the hot path: a `switch` on a small enum, inlined per case.

## 3. The 17 Formats in One Table

`src/fw_fmt.c` holds one `fw_fmt` row per format. Everything else — CLI tokens and aliases, record width, arithmetic parameters, render width — is read from that row, which is why each format is a table entry rather than a source file.

| id | name | bytes | kind | parameters |
|---|---|---|---|---|
| 0 | FP4 | 1 | FK_BIN | E=2 M=1 bias=1 |
| 1 | FP6 | 1 | FK_BIN | E=3 M=2 bias=3 |
| 2 | FP8(E4M3) | 1 | FK_BIN | E=4 M=3 bias=7 |
| 3 | FP8(E5M2) | 1 | FK_BIN | E=5 M=2 bias=15 |
| 4 | FP16 | 2 | FK_BIN | E=5 M=10 bias=15 |
| 5 | BF16 | 2 | FK_BIN | E=8 M=7 bias=127 |
| 6 | TF32 | 4 | FK_BIN | E=8 M=10 bias=127 |
| 7 | FP32 | 4 | FK_BIN | E=8 M=23 bias=127 |
| 8 | Dec32[BID] | 4 | FK_DEC | 7 digits, emax=96, bias=101 |
| 9 | DPD32 | 4 | FK_DPD | 7 digits, emax=96, bias=101 |
| 10 | FP64 | 8 | FK_BIN | E=11 M=52 bias=1023 |
| 11 | Dec64[BID] | 8 | FK_DEC | 16 digits, emax=384, bias=398 |
| 12 | DPD64 | 8 | FK_DPD | 16 digits, emax=384, bias=398 |
| 13 | x87 | 16 | FK_X87 | E=15 M=63 bias=16383 (no implicit bit) |
| 14 | FP128 | 16 | FK_Q128 | E=15 M=112 bias=16383 |
| 15 | Dec128[BID] | 16 | FK_BIGDEC | 34 digits, emax=6144, bias=6176 |
| 16 | DPD128 | 16 | FK_DPD | 34 digits, emax=6144, bias=6176 |

## 4. Binary Formats

**FK_BIN** (fp4 … f64, ten formats). `bin_mul` makes the implicit bit explicit, performs one integer multiply on the significands, then shifts back to `M+1` bits, inspects the guard and sticky bits, rounds half-to-even, renormalizes, and tests `emax`/`emin`, producing infinity or a subnormal. The only floating-point value in the whole path is the *start* number, which enters through `bin_from_double` once.

**FK_X87** (80-bit extended). 64-bit significand stored explicitly (no hidden bit), 15-bit exponent. `x87_mul` is one `fw_u128_mul64` (64×64→128), then normalize, round on the discarded bits, adjust the exponent. `long double` is never used — its width and rounding differ between compilers.

**FK_Q128** (binary128). 112-bit significands, so `q128_mul` forms a 224-bit product with `fw_u256_mul` (4×4 limbs, `u256_add_at` carries), locates the leading bit with `fw_u256_bit_length`, shifts to 113 bits, computes sticky as the OR of everything discarded, rounds half-to-even, and lets a rounding carry bump the exponent.

## 5. Decimal Formats

**FK_DEC** (dec32/dec64, BID). Coefficient in `man`, exponent in `exp`. `dec_mul` computes an exact 128-bit product (`fw_u128_mul64`) and `dec_round` reduces it to the format's digit count with **one** half-to-even rounding plus a sticky bit, dividing by 10 and incrementing the exponent as required.

**FK_BIGDEC** (dec128, BID). Coefficient is a decimal string in `coeff[40]` (≤ 34 digits). `bigdec_mul` does decimal long multiplication into a stack buffer (`dec_str_mul`), then a single rounding at the 34-digit boundary with a sticky computed from the remaining digits. Because the coefficient is decimal, the exponent must be reduced by however many zeros were appended during normalization — omitting that was one of the two bugs fixed in this rewrite.

Packing for `--dump` and bit display converts the low 33 digits into `u256` and emits `sign | combo5 | exponent continuation | 110-bit coefficient`; for a leading digit ≥ 8 the combination field switches to the `11` + exponent-MSB form.

**FK_DPD** (dpd32/64/128). Coefficient is `uint8_t digits[34]` with a digit count. `dpd_mul` multiplies by the factor's integer ratio, digit by digit with carry, then drops `k` trailing digits and rounds on the most significant dropped one. Three digits pack into 10 bits through the `dpd_encode3` / `dpd_decode3` tables.

There is **no startup self-check** any more. The declet round-trip over all 1000 triplets is part of `ea-FRDT 0 --self-test`, which reports `checks=1017 FAILS=0`; a broken declet table fails there rather than during a run.

## 6. The Wide-Integer Layer

`fw_u128` (2 words) and `fw_u256` (4 words) live in `src/fw_num.c`: 64×64→128 via 32-bit quarters, 128×128→256 and 4×4 schoolbook via `u256_add_at` carry propagation, division by 10 and by small constants, decimal conversion. No `__int128`, no heap, no third-party bignum. See `UINT256_EN.md` for the algorithms and the carry bug that was found and fixed.

## 7. Dynamic Worker-Pool Concurrent Mode

`-m all` builds a chain (default 13 of 17 formats; `--only` overrides), splits every format into `-j/--jobs` single-threaded walk tasks (default `ALL` = logical cores), and queues them in format order. Pool size is `min(total tasks, logical cores)`; each pool thread loops on an atomic task counter, runs one task and immediately claims the next, possibly a different format, with **no format barrier**:

```c
typedef struct all_task {
    const fw_fmt *f;
    fw_val start, fac;
    fw_step_mode sm;
    double delay_ms;
    int fmt_slot;
    fw_result res;     /* owned by this task */
    fw_progress prog;  /* live progress slot for this task */
} all_task;
```

- Every task owns its `res` and `prog`; pool threads share only the atomic task counter, and the main thread aggregates per format after join (steps summed, elapsed max, reason/value from the task with the most steps).
- The live block draws one line per pool thread from that thread's current task (format `--` when idle) under a header `线程池 P worker · X/T 完成 · 动态领取格式，无格式屏障`; the main thread polls in ≤1 ms slices and redraws every `-r` ms until all tasks finish.
- `--sleep <system|ms>` pauses pool threads between tasks (default system, numeric clamped to 10..1000 ms); `--thread-summary` appends a per-thread table (JSON adds a `threads` array).
- `-l N` repeats the chain N times in format order and sums each format's steps; `-l -1` is rejected in this mode because there is no monitor loop to interrupt.
- `--boost`, `--preset iron` and `--dump-events` are single-format only; `--priority` (process-wide, six levels, red stability warning for `high`/`realtime`) works in single-format, ALL, pairwise and probe; `--pin` works in both (ALL mode is hard-pinned by default: pool thread k gets `(base + k) % logical_cores`, and `--pin` only shifts `base`); `--dump` in ALL mode writes just the 256-byte header, since records of different widths cannot interleave in one stream.
- The process-global progress mirror (`g_result`) is switched off for the run: with several concurrent tasks it has no single owner, so no thread renders or writes it.

## 8. Input Validation and Safety

Validation happens before any worker starts, and every rejection goes to stderr with exit code 2 and an empty stdout:

- factor must be finite and positive; start must be finite when numeric; special starts (`min-normal`, `max-finite`) are mutually exclusive with a numeric start;
- `--digits` is `-1` or `0..100`; `--steps` is `0..1000000000`; `--loop` is `-1` or `1..1000000`; `--pin` must be an existing core;
- `--only`, `-j`, `-l` only apply to `-m all`; `--boost`, `--preset iron`, `--dump-events` only to a single format (`--pin` applies to both);
- `--pairwise` accepts only the whitelist `dec32,dpd32`, `dec64,dpd64`, `f32,tf32` and conflicts with all/loop/only/jobs/steps/dump/pin/boost/events;
- `--probe boundaries` is a standalone mode with the same exclusions;
- unknown formats, tokens, `--showbits` values and presets are errors, not fallbacks.

Inside the walk there is a `2^120` step ceiling (`FW_SAFETY_BITS`) that no realistic run reaches, and an optional wall-clock cap (`-t`, `--max-seconds`, `--preset iron`) checked once per step.

## 9. Bilingual UI and Colour

Every user-visible string goes through `fw_tr("中文", "English")`, selected by the global `g_lang` (`zh` default, `-lang en`). ANSI constants are plain string macros (`C_RST`, `C_BOLD`, `C_DIM`, `C_CYAN`, `C_GREEN`, `C_YELLOW`, `C_RED`, `C_MAGENTA`) defined where they are used (`src/fw_cui.c`, `src/fw_walk.c`); on Windows `fw_console_init` sets code page 65001 and enables `ENABLE_VIRTUAL_TERMINAL_PROCESSING`, so the same escape sequences work in cmd, PowerShell and Windows Terminal.

The presentation layer is one module (`fw_cui.c`): banner, section rules, key/value lines, table header/row, the live line and the value text of the concurrent live block, plus the `[ERR]` / `[!!!]` stderr prefixes. No engine prints anything itself. The `-m all` block is rendered by the main thread alone: each worker only publishes its step count, elapsed time and rendered value into its own `fw_progress` slot (`seq` guards the value text, `fw_progress_read()` reads it consistently), and the main thread takes a snapshot every `-r` ms and redraws, so workers never interleave `printf` and no logging lock is needed.

## 10. Verification

- `ea-FRDT 0 --self-test` — 1017 checks: DPD triplet round-trip, u128/u256 arithmetic, pack/unpack widths, render smoke tests.
- `tests/run_tests.ps1` — endian and raw dump checks, 99 CLI contract assertions (step 6 calls `tests/verify_cli_contract.ps1`), dump parity against the retired C++ binary (16/17 byte-identical), exact-model oracles for fp128 and dec128, and a packaging round trip that installs the library and builds an external consumer.
- `tests/run_format_matrix.ps1` — all 17 formats plus the pairwise/probe modes.
- `build-c23cmake/test_capi.exe` — the C ABI library, including concurrent callers.
