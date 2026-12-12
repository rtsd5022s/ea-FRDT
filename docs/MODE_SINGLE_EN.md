# Single-thread mode

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.


## What single-thread mode is

Without `-m all`, one format runs on the main thread: no worker pool, no monitor thread, no scheduling overhead. The loop walks step by step and prints each step until an exit reason fires.

```
ea-FRDT 0 -m fp32
ea-FRDT 0 -m dec64 -k 1.5
ea-FRDT 0 -m x87 -t 10
```

The first positional argument is `delay_ms` (per-step throttle, `0` = no throttle); the start value is always `-a`, never positional. A missing positional in single format now prints one stderr line (`error: missing positional delay_ms …`) and exits `2`, without reprinting the help page.

## Startup sequence

1. Windows: `timeBeginPeriod(1)`, UTF-8 console, ANSI virtual-terminal processing under `#ifdef _WIN32`; register the SIGINT (Ctrl+C) handler.
2. Parse argv: `parse_options` collects every switch into one `Options` struct (18 fields), including `-y/--yes`, `--steps`, `--max-seconds`, `--pairwise` and `--probe`; the single positional `delay_ms` is mandatory.
3. Select the format via `-m`, validate parameters, then call the format's drive function (`--pairwise`/`--probe` take their own entry points and never join the chain).

## Arguments

**`-m <format>`**: select format; default `f32`. See the 17-format list in PARAMETERS.

**`-a <start>`**: start value; default `1.0`.
- Plain number `-a 1.5`; scientific `-a 1.5e-3`; engineering; raw bits `-a 0x3F800000`.
- Keywords: `min-normal`/`min` (smallest normal positive), `max-finite`/`max` (largest finite).
- Negative values walk toward `-inf`; NaN/Inf rejected.

**`-s` / `--subnormal`**: start at the smallest subnormal positive; mutually exclusive with `-a`.

**`-k <factor>`**: per-step multiplier, default `1.02`; `>1` upward to overflow, `0<r<1` downward to zero; `0`/negative/NaN/Inf rejected; scientific notation accepted.

**`-g <mode>`**: step mode, default `x1.02` (alias `x102`).
- `mululp`: multiply by `1 + 1 ULP`
- `addulp`: add `1 ULP` to the mantissa
- `subulp`: subtract `1 ULP` from the mantissa (descending)

**`-f <fmt>`**: `eng` (default, exponent multiple of 3) / `sci` / `full`.

**`-d <n>` / `--digits <n>`**: sci/eng decimals; default `6`, `-1` = full, valid `-1` or `0..100`.

**`--bits hex|bin|off`** (`--showbits`): parenthesized bit pattern; `bin` groups sign/exponent/coefficient; default `off`.

**`-t <sec>`**: timeout seconds; default `0` (run until a termination reason); negative clamps to `0`.

**`-l <n>`**: loop count; default `1`; `0` treated as `1`; `-1` infinite; `>1` repeats (cap 1,000,000); values `< -1` rejected.

**`-q` / `--quiet`**: suppress the banner, the engine card, the live line and the summary card; the result is still captured in `RunResult`, and the run closes with one `TOTAL <n> steps · <reason> · wall <t>` footer (omitted under `--json`, which owns stdout). `--dump`/`--dump-events` imply quiet and keep that same footer.

**`--json`**: one machine-readable object (format/steps/elapsed/steps_per_sec/reason/final_value/params/system/timestamp).

**`--dump <file>`**: single-format mode only. Fixed 256-byte schema v2 header (header CRC-32 + payload CRC-32 + explicit payload length/record geometry/run snapshot) followed by per-step records; verify both CRCs and length with `python dump_inspect.py <file>`. `-m all` runs concurrent mixed-width workers and does not serialize records; it emits only a flags bit2=empty stub. Full offset table: the dump section in `IMPLEMENTATION_EN.md`. `--dump-packed`/`--dump-endian` control record width and byte order.

**`--lang zh|en`**: UI language; default `zh`.

## Main loop

The single driver `fw_walk_format` loops: compute the next value → increment the step counter → classify NaN / overflow / underflow / identity → check the `2^120` ceiling and the `--steps` cap → write the dump record (single-format dumps only) → refresh the live line at the `-r` cadence (default 1000 ms) → check the wall-clock cap → sleep `delay_ms`. Pseudocode:

```
current = start; steps = 0; t0 = now
while (!exited) {
    if (wall cap elapsed) { reason = timeout; break }
    current = step(current)          // factor / mululp / addulp / subulp
    steps++
    classify(current)                 // overflow / underflow / identity / nan
    if (steps hit --steps) { reason = fixed-steps; break }   // before the record is written
    if (live && refresh due) redraw live line
    if (delay_ms > 0) sleep(delay_ms)
}
store result in fw_result; live single runs print the summary card, then the TOTAL footer
```

All 17 formats share this one driver: `fw_val_step` dispatches to `bin_mul` / `x87_mul` / `q128_mul` / `dec_mul` / `bigdec_mul` / `dpd_mul`, so caps, reasons and the footer are identical by construction — DPD included.

## Exit detection by path

- **FK_BIN (FP16/FP32/FP64 and the rest of the binary family)**: the product is re-normalized and checked against `emax`/`emin`; overflow sets the `inf` flag, underflow to a zero significand, subnormals are produced explicitly. No FPU comparison is involved — these are integer predicates.
- **FK_BIN narrow formats (FP4/FP6/FP8/BF16/TF32)**: the very same function with different `E`/`M`/`bias`; exponent all-ones = overflow, exponent all-zero with zero significand = zero, subnormal path shared.
- **x87 / FP128**: pure integer arithmetic; exponent compared against Emax/Emin; intermediate products use `fw_u128_mul64` (x87) and `fw_u256_mul` (FP128).
- **BID dec32/64/128**: overflow uses top-digit exponent `exp10 + digits - 1 > Emax` (Emax 96 / 384 / 6144); underflow compares against Emin (−95 / −383 / −6143).
- **DPD ×3**: same decimal boundary predicates on `digits[34]`; the declet pack/unpack round-trip is verified by `ea-FRDT 0 --self-test`, not at startup.

## Seven enumerated exit reasons

- `overflow->inf`, `underflow->0`, `identity->stop` (no progress), `safety->limit` (`2^120` counter), `timeout`, `nan->nan` (tested first, but no engine turns a finite start into a NaN), `fixed` (only opt-in `--steps <n>`; JSON token `fixed`, terminal text `fixed-steps`).
- Non-enum outer messages: only `cancelled` (confirmation declined/timed out, mainly `-m all`); Ctrl+C produces no message and exits via `_Exit(130)`.

## Timeout and loops

`-t 10` stops after 10 s; the atomic timeout flag is checked each iteration; on stop the reason is `timeout`. `-l 3` repeats the walk three times (reset to start after each pass); `-l -1` repeats indefinitely. Combined with `-t 0`, `-l -1` raises a level-1 confirmation warning in `-m all` (a warning, not a hard rejection); pairing a timeout is strongly recommended, especially over SSH.

## Ctrl+C

The handler calls `fw_teardown_on_exit()` and then `_Exit(130)`: it sets no flag, does not wait for the loop and prints no summary — the process is gone immediately.

## Reference baselines (×1.02 from 1.0, overflow steps)

Approximate anchors, machine-dependent; see `BASELINE_EN.md` for the maintained table:

| Format | Order of magnitude |
|---|---|
| FP4/FP6/FP8 | a handful to a few hundred steps |
| FP16 | ~600 |
| BF16/TF32/FP32 | a few thousand |
| Dec32 / DPD32 | ~11,279 |
| FP64 | tens of thousands |
| Dec64 / DPD64 | ~44,767 |
| x87 / FP128 | hundreds of thousands |
| Dec128 / DPD128 | seven figures |

## Input validation (hard exits, code `2`, stderr)

Unknown format/flag; unparseable start/factor; factor 0/negative/non-finite; `--loop < -1` or `> 1,000,000`; conflicting `-a`/`-s`; malformed `0x` pattern. Negative timeout clamps to `0` rather than rejecting; `--loop 0` is treated as `1`. Error strings pass through `sanitize()`.

## Exit codes

- `0`: normal end (any driver reason); Ctrl+C gives `130`.
- `1`: slow-format confirmation declined/timed out (`cancelled`); single-format runs never hit that gate.
- `2`: argument/validation error (missing positional `delay_ms` included).

## Choosing a format

- Quick smoke: FP32/FP64; low precision: FP4/FP6/FP8; high precision: FP128/Dec128; decimal behavior: dec32/64/128 or DPD×3; 80-bit extended: x87.
- `-q` suppresses flooding on very long formats; `--bits bin` inspects field transitions; `--dump` records every raw record for offline replay.

## Latency argument

The first positional argument `delay_ms` is the per-step wait: `0` = unthrottled, `10` = 10 ms per step for slow-motion observation. It is implemented with `fw_sleep_ms` (a high-resolution waitable timer on Windows, `clock_nanosleep` with an absolute deadline on POSIX, the last ~1.2 ms spent spinning on `YieldProcessor()`); measured `1` ≈ 1.002 ms and `10` ≈ 10.008 ms.

## Output and colour

stdout carries results, stderr carries errors. An interactive run prints a banner (version, compiler, CPU, thread counts, timer source), an `engine` card (format, layout, range, precision, start + bits, factor, limits), the live line, and a `summary` card (steps, reason, final value, wall clock + throughput, optional peak rate and dump stats). `-q` trims all of that for scripting but still leaves the closing `TOTAL …` footer, so a quiet run keeps reporting steps, reason and wall clock. ANSI colours: cyan banners, grey info, green throughput, yellow warnings, red errors; terminals without ANSI support show escape remnants. `--lang` switches the `tr()` pair.

## Notes

1. Without `-q`, long walks (FP128/Dec128) flood the screen; use `-q` or `-t`.
2. `-g addulp` takes the most steps (one ULP per step); `-g mululp` grows step size with magnitude.
3. `-a max-finite -k 0.5` measures descent from the largest finite value toward zero.
4. Single mode does not pin cores; the OS may migrate the thread.
