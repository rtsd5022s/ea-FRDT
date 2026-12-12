# Baseline Results (reference measurements)

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.


Environment: Intel i7-6700 (4C/8T, 3.4 GHz), Windows 10 x86_64, hand build `clang 23.1.3 -std=c23 -O2` (twelve C translation units).
Command: `ea-FRDT 0 -m <format> -q` (from 1.0 × 1.02 to the natural stop). Times are the median of three runs.

> Steps and times below are **reference measurements of the current C tree on that machine**. Steps are fixed by bit width and Emax and reproduce exactly on any build; wall times vary with CPU, optimization level and compiler, and rows below 1 ms carry timer granularity. When comparing BID vs DPD, look at whether equal-width step counts agree, not at absolute milliseconds.

## Single-thread step baseline (1.0 × 1.02 to the natural stop)

| Format | Steps (ref.) | Time (ref.) |
|---|---|---|
| FP4 (E2M1) | 16 (`identity->stop`) | ≈0.04 ms |
| FP6 (E3M2) | 16 (`identity->stop`) | ≈0.04 ms |
| FP8 (E4M3) | 16 (`identity->stop`) | ≈0.04 ms |
| FP8 (E5M2) | 16 (`identity->stop`) | ≈0.04 ms |
| FP16 | 574 | 0.12 ms |
| BF16 | 3913 | 0.53 ms |
| TF32 | 4623 | 0.65 ms |
| FP32 | 4481 | 0.59 ms |
| Dec32 (BID) | 11279 | 2.13 ms |
| DPD32 | 11279 | 5.93 ms |
| FP64 | 35843 | 4.83 ms |
| Dec64 (BID) | 44767 | 13.68 ms |
| DPD64 | 44767 | 25.76 ms |
| x87 (80-bit) | 573521 | 58.08 ms |
| FP128 | 573521 | 140.78 ms |
| Dec128 (BID) | 714521 | 436.30 ms |
| DPD128 | 714521 | 516.34 ms |

## Notes

- FP4/FP6/FP8 hit `identity->stop` from 1.0: 1.0×1.02 rounds back to 1.0 in these tiny formats, so the walk stops after 16 identical steps (`FW_IDENT_LIMIT`) and reports `identity` with `steps=16`.
- Dec32/DPD32 match (11279), Dec64/DPD64 match (44767), Dec128/DPD128 match (714521): under the same decimal arithmetic, BID and DPD codecs agree on step counts.
- x87 and FP128 measure close (573521) here; both are pure software at a 15-bit exponent scale, and time differences come from their wide-mantissa multiplies.
- Dec128(BID) carries a 113-bit coefficient through `fw_u256` big-integer multiply and is the heaviest; DPD128 walks a decimal digit array declet by declet. On narrow widths DPD is slightly slower than BID due to lookup/per-digit overhead; which path wins shifts with coefficient width — trust local measurement.
- `-q` now only suppresses the live lines: the run still ends with one `TOTAL <n> steps · <reason> · wall <t>` footer. It does not affect the readings, because elapsed time comes from `RunResult` and excludes printing.
- **fp128 and the retired binary.** A `--steps 200` fp128 dump differs from the retired C++ binary on 678 of 3184 payload bytes, and the retired binary is the one that is wrong: it carries the `fw_u256_mul` carry over-count described in `UINT256_EN.md`. `tests/oracle_fp128.py` (an exact 112-bit RNE model) accepts **199/199** records of this tree and rejects **197/199** of the retired binary's. The C tree is the authority here, and `tests/verify_parity.ps1` reports the difference as INFO rather than a failure. The other 16 formats stay byte-identical to it.

## Default `-m all` scope

The default chain has 13 formats and excludes:

- DPD32/DPD64/DPD128 (software decimal declets; the confirmation notes they are markedly slower than the binary formats)
- Dec128(BID) (`fw_u256` wide-coefficient multiply; the confirmation notes it runs roughly 2–3× slower than DPD128)

Add them with `--only dpd32,dpd64,dpd128,dec128`; this confirmation gate exists only in `-m all`.

## Common parameter examples (see PARAMETERS_EN.md for semantics)

- `-m fp32` single; `-m all` concurrent default 13-chain (DPD×3 and Dec128 excluded)
- `--only fp32,fp64`: subset
- `-g x1.02` (default) / `-g mululp` / `-g addulp` / `-g subulp`
- `-k 1.01` custom factor; `-a max-finite`; `-a min-normal`; `-s` smallest subnormal start
- `-a 0x3f800000`: FP32 1.0 raw-bit start (hex start uses `-a`; `-s` takes no argument)
- `-l 3` three passes; `-t 10` ten-second timeout
- `-j 0,2`: cores, zero-based (first core is 0); `-q` quiet; `--dump f.bin` records under schema v2 (header+payload dual CRC-32 and record geometry checked by `dump_inspect.py`; single-format mode only; `-m all` emits only an empty stub)
- `--lang zh|en`: UI language (default `zh`)
