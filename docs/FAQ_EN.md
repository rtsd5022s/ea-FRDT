# Frequently Asked Questions (QA)

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.


This file consolidates verified behavior. For CLI semantics see `PARAMETERS_EN.md`, architecture `IMPLEMENTATION_EN.md`, measured steps `BASELINE_EN.md`; on disagreement the source and those docs prevail.

## 1. Dependencies and build

### Q: Does Dec128 depend on `__int128`?
**A: No, and nothing in the tree does.** The Dec128(BID) 113-bit coefficient goes through `fw_u256` in `src/fw_num.c` (four 64-bit words, schoolbook multiply, carry via `u256_add_at`); x87's 64×64 and fp128's 112×112 products go through `fw_u128_mul64` / `fw_u256_mul`. There is not even an `#ifdef` fallback.

### Q: Do x87 and FP128 depend on libquadmath?
**A: No.** Pure software integer simulation; no libquadmath, no `long double`, no `__float128`.

### Q: Is MSVC supported?
**A: No.** The toolchain must be GNU/Clang (MSYS2 clang64 / GCC). Every header starts with `#if defined(_WIN32) && !defined(__MINGW32__) #error ...`, which rejects both MSVC cl.exe **and** LLVM's official prebuilt clang targeting `x86_64-pc-windows-msvc` (that clang defines `_MSC_VER` but not `__MINGW32__`). On Windows you must use MSYS2 clang64 (target `x86_64-w64-mingw32`).

### Q: Third-party libraries?
**A: None.** No Boost/Eigen/libquadmath; implementation lives in `include/` and `src/`; the C ABI static library lives in `libeafrdt/`.

### Q: Does the Windows static exe need a runtime?
**A: With `-static` it runs on Windows x86_64 without an extra runtime install; binary size varies with optimization, see the actual build.**

### Q: Linux / macOS?
**A: Buildable from source.** Linux uses GCC/Clang and `pthread`; `physical_cores()` returns `0` on Linux (banner hides physical core count). Windows artifacts are the primary release; other platforms build via CMake.

## 2. Formats and step counts

### Q: Which formats?
**A: 17 total; the default `-m all` chain has 13:**
FP4 → FP6 → FP8E4M3 → FP8E5M2 → FP16 → BF16 → TF32 → FP32 → Dec32(BID) → FP64 → Dec64(BID) → x87 → FP128.

**Excluded by default (add with `--only`):** DPD32, DPD64, DPD128, Dec128(BID).

### Q: Reference step counts (1.0 × 1.02 → overflow)?
**A: Full table in `BASELINE_EN.md`.** Order of magnitude: FP32 ≈ 4481, Dec32/DPD32 ≈ 11279, FP64 ≈ 35843, Dec64/DPD64 ≈ 44767, x87/FP128 hundreds of thousands, Dec128/DPD128 seven figures. Steps are mostly determined by width and Emax and fairly build-stable; times vary with machine and optimization.

### Q: Are DPD and Dec128 in the default chain?
**A: No.** They are slow software paths; add them with `--only dpd32,dpd64,dpd128,dec128`, or run single-format `-m dpd64` (no confirmation gate in single mode).

### Q: BID vs DPD?
**A: BID keeps a binary-integer coefficient and adjusts by 10^n; DPD keeps a decimal digit array and multiplies declet-wise with carry. Different encoding and arithmetic, both within IEEE 754-2008 decimal Emax/Emin.**

## 3. Stepping modes

### Q: Default step?
**A: Multiply `1.02` (`-k 1.02` / `-g x1.02`).**

### Q: `-k 1`?
**A: No progress; exits `identity->stop`.**

### Q: `-k 0`, negative, NaN/Inf factor?
**A: Hard exit code `2` with a stderr error; these are invalid input, not runtime outcomes.**

### Q: factor < 1?
**A: Descending walk to `underflow->0`.**

### Q: `-g mululp` / `addulp` / `subulp`?
**A: `mululp` multiplies by `1 + 1 ULP`; `addulp` adds one ULP; `subulp` subtracts one ULP (descending).**

## 4. Start values

### Q: Default start?
**A: 1.0. The first positional argument is `delay_ms` (throttle), not the start value.**

### Q: Negative start?
**A: Use `-a -1` (walks toward `-inf`); a negative value is never a positional argument.**

### Q: `-a max-finite` / `-a min-normal` / `-s`?
**A: `max-finite` = largest finite positive; `min-normal` (alias `min`) = smallest **normal** positive; `-s` (`--subnormal`) = smallest **subnormal** positive; `-a` and `-s` are mutually exclusive.**

### Q: Raw hex start?
**A: `-a 0x3f800000`, interpreted as bits for the target format; a malformed `0x` token exits `2`.**

## 5. Safety and guards

### Q: Can `-l -1` run without a timeout?
**A: It starts, but in `-m all` a level-1 yellow `[!]` confirmation warns that a timeout is recommended; press `y` within 10 s to continue, otherwise `cancelled`. It is not a hard rejection; single mode skips the gate. Always pair a timeout over SSH.**

### Q: Factor close to 1?
**A: There is no “reject if close to 1”. `-k 1` yields `identity->stop`; a factor `< 1e-10` raises only a level-1 warning in `-m all` (many steps ahead); the real backstop is `safety->limit` (`2^120`).**

### Q: What happens before DPD / Dec128?
**A: Only in `-m all`: including DPD×3 or Dec128 raises a level-2 red `[!!!]` confirmation; press `y` within 10 s, otherwise `cancelled`. Single mode runs directly.**

### Q: Invalid input exit code?
**A: Code `2` on stderr for usage/validation errors (missing positional `delay_ms` included); `0` for a normal end; `1` for a declined/timed-out slow-format confirmation (`cancelled`); `130` immediately on Ctrl+C.**

### Q: Malicious hex / ANSI escapes?
**A: Malformed `0x` is rejected; echoed user input passes through `sanitize()` (ESC/C0/DEL stripped) against terminal injection.**

## 6. Format-serial mode

### Q: What does `-m all` do?
**A: It walks the chain one format at a time: the current format gets `-j` workers (1 by default, single-threaded) and the next format starts only after every worker of the current one has been joined; the default shape is one thread finishing one format before the next gets its turn. Workers are value-copied, no shared mutable state, no locks.**

### Q: `-j` syntax?
**A: Worker counts per format, in chain order: `-j 4` = 4 for every format; `-j 3` = 3 for the first format and the last entry (3) carries on to the rest; `-j 1,3` in order; `-j 1-4` is an inclusive range equal to `-j 1,2,3,4` (mixed forms like `1-3,2` work), and when the spec has fewer entries than the chain the last entry carries on to the remaining formats; non-positive values fall back to 1, values above the logical core count are capped, extra entries are ignored; a descending or truncated range (`4-1`, `1-`) exits 2; omitted = 1 per format. Core pinning is `--pin` (`-m all` is already hard-pinned by default), not `-j`.**

### Q: How do several workers of one format run?
**A: They walk the same deterministic chain (equal steps, summed in the row) and run in parallel only inside that format's own slot; the next format begins after all of them finish, so at most `min(-j value, logical cores)` threads exist at once.**

### Q: Cache-line isolation?
**A: No. There is no `WorkerSlot` and no `alignas` in the C build: each worker keeps its state on its own stack and only it writes there; results are merged into `agg[]` per format and read once by the main thread after join, so no cache line is contended.**

### Q: Ctrl+C?
**A: The handler calls `fw_teardown_on_exit()` (restores timer resolution and terminal mode) and then `_Exit(130)`: no flag, no waiting for workers, no summary table, no result record.**

## 7. Display

### Q: Bit-pattern switch?
**A: `--bits hex|bin|off` (`--showbits`), default `off`; `bin` groups sign/exponent/coefficient. There is no `-x` flag.**

### Q: `-q`?
**A: It suppresses the live per-step and finish lines, leaving only the one-line `TOTAL <n> steps · <reason> · wall <t>` footer printed on exit; the result still lands in `RunResult`. `--json` owns stdout and never prints that footer; `--dump`/`--dump-events` imply quiet and keep the same footer.**

### Q: Monitor elapsed format?
**A: Layered by magnitude (s → m:s → h:m:s → d:h:m:s …), refreshed in place with `\r`.**

## 8. Exit reasons

Driver reasons (seven enums):

- `overflow->inf`
- `underflow->0`
- `identity->stop` (no progress)
- `safety->limit` (`2^120` counter)
- `timeout`
- `nan->nan` (next step turns NaN). The test runs first, but all 17 formats are integer engines, so a finite start never becomes NaN and a real run never reports it
- `fixed` (only opt-in `--steps <n>`; exact N-step cap; JSON token `fixed`, terminal text `fixed-steps`)

Outer control messages (not enums): `cancelled` (confirmation declined/timed out, mainly `-m all`). `sigint` is no longer a reason token — Ctrl+C ends the process with exit code `130`.

## 9. Language

### Q: Default language?
**A: Default `zh`; `--lang en` switches to English. Apart from Ctrl+C, which exits via `_Exit(130)`, every UI string (warnings, errors, notes) goes through `tr(zh,en)`.**

## 10. Version and maturity

### Q: Where is the version?
**A: Tracked in `CHANGELOG.md` and git tags; this file does not pin a number.**

### Q: Is it stable?
**A: Under active iteration; trust measured behavior and the `BASELINE_EN.md` reference table; numeric results can differ across builds.**
