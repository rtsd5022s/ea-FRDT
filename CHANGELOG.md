# Changelog

## Unreleased

### Repository presentation, release assets, and contributor entry points

- **README first screen** now leads with a real terminal demo, three Quick Start
  commands, and the supported-format table; platform and compiler restrictions
  moved below the build matrix. CI matrix table corrected to the four current
  jobs (`linux-gcc`, `linux-clang`, `windows-clang64`, `windows-ucrt64-gcc`).
- **Real-output terminal snapshot**: `assets/demo-terminal.svg` is rendered
  directly from the captured `--lang en 0 -m f32 --steps 3` output.
- **Linux static release binary**: `linux-gcc` CI job now compiles, self-tests,
  and uploads `ea-FRDT-linux-x86_64` (`-Os -flto -static -s`).
- **Release packaging**: Windows release binary packed as a `.zip`, Linux static
  binary compressed as `.gz`, and `SHA256SUMS` published alongside them.
- **Community/contributor entry points**: added `SUPPORT.md`, `ROADMAP.md`,
  `.github/ISSUE_TEMPLATE/config.yml`, a welcome GitHub Discussion, and fixed
  stale `clang++`/`g++` compiler labels in existing issue templates.

## v1.0.7 (2026-12-23)

### Dynamic worker pool, `-j ALL`, process sleep and per-thread summary

- **`-j` defaults to `ALL`** (all logical-core task copies per format); the
  literal `-j all` / `--jobs all` token is also accepted, case-insensitively,
  and may be mixed with numeric entries (`all,2`). Explicit counts, ranges
  and last-entry carry-on keep working; empty/negative/malformed specs still
  exit 2.
- **No-barrier dynamic scheduler**: `-m all` now builds a format-major task
  queue (each format has `per[i]` copies) and runs a pool of
  `min(total tasks, logical cores)` pinned threads. Every thread runs one
  format task at a time and immediately claims the next when done, never
  waiting for other formats or threads; `-m all` therefore no longer has a
  per-format join barrier. Concurrent `--sample-window` sampling is now
  protected by an atomic spin lock in `fw_rate_push`.
- **Process sleep flag**: `--sleep <v>` (aliases `--sleep-ms`,
  `--process-sleep`) inserts an inter-task pause on pool threads; default
  `system`/`auto`/`default` follows OS scheduling (`process_sleep_ms: 0`),
  numeric values clamp to 10..1000 ms. `-m all` only; single-format use exits 2.
- **Per-thread summary flag**: `--thread-summary` (aliases
  `--threads-summary`, `--show-threads`, `--per-thread`) appends a per-thread
  table (thread/core/tasks/steps/elapsed/rate/last format/last value) in human
  output and a `threads` array in `--json`; `pool_threads` and
  `process_sleep_ms` are always emitted in all-mode JSON. `-m all` only.
- **Live block**: one line per pool thread now shows that thread's current
  format (or `--` while idle), current value/core/elapsed/rate, and a pool
  header (`-- 线程池 N worker · X/Y 完成 · 动态领取格式，无格式屏障`).
- **Help and display text overhaul** — `-h/--help` is now fully bilingual
  (zh/en) with every switch, alias, default, range, standalone mode, example
  and exit code; English help no longer leaks Chinese strings. Engine card,
  summary card, probe table and banner labels/values are localized (format
  families, layouts, precision, start kinds, step modes, dump/events details).
- Tests: contract checks grew to 136 (M46–M54 cover `-j` ALL default and
  `all` token, sleep clamping, thread summary and guards); parameter matrix
  grew to 427 checks. Docs updated across README/CN/EN, PARAMETERS, MODE_ALL,
  COMPLEXITY, FAQ, IMPLEMENTATION, WORKING and tests/README.

### CLI parser edge-case audit

- **`--only` hardening**: an empty value (`--only ""`) used to fall back to
  the default 13-format chain; it now exits 2. Duplicate names and aliases
  (`--only f32,f32`, `--only f32,fp32`) are deduplicated instead of counting
  the same format twice, trailing commas (`--only f32,`) and overlong tokens
  exit 2, and tokens beyond the chain capacity are still validated.
- **`-j/--jobs` hardening**: an empty spec and negative counts (`-1`, `-2--1`)
  used to be accepted as 1 worker; they now exit 2. The parser validates the
  whole spec even after the chain slots are full, so a trailing invalid token
  such as `--only f32 -j 1,bad` can no longer slip past the cap. Integer
  overflow is rejected via `errno`/`ERANGE`, and values above the logical-core
  count are still clamped cleanly during parsing.
- **`--pin` / integer parsing**: `--pin -1` used to hit the internal “disabled”
  sentinel and silently turn pinning off; negative and overflowing core ids now
  exit 2 (`parse_int_arg` rejects `ERANGE` for every integer option).
- **`--sample-window`**: negative values now exit 2 as documented instead of
  being clamped to 0.
- **`--pairwise`**: a missing comma now prints an explicit error before exiting
  2 instead of exiting silently.
- Tests: contract checks grew to 127 (M37–M45 cover empty/duplicate/trailing
  `--only`, empty/negative/tail-invalid `-j`, negative/overflowing `--pin`,
  negative `--sample-window`); `run_param_matrix.ps1` grew to 426 checks.

### Process priority flag

- Added `--priority <level>` (aliases `--prio`, `--process-priority`) for a
  process-wide priority distinct from the single-thread `--boost`: six levels
  `low`, `below-normal`, `normal`, `above-normal`, `high`, `realtime`
  (case-insensitive, with `idle`/`below`/`above`/`rt` aliases). Default is
  `normal`, and passing no flag leaves the inherited process priority untouched.
  Windows maps to `SetPriorityClass` (Idle / BelowNormal / Normal / AboveNormal /
  High / Realtime); POSIX maps to `setpriority` nice 19/10/0/-5/-10 and uses
  `SCHED_RR` priority 1 for `realtime`.
- `high` and `realtime` print a red `[!!!]` warning on stderr about possible
  system instability (and unresponsiveness for `realtime`); stdout stays
  machine-readable for `--json`. If the OS refuses the change, a yellow warning
  is printed and the run continues at the current priority. Unknown levels or a
  missing value exit 2 with empty stdout.
- Works in single-format, `-m all`, `--pairwise` and `--probe`; `--boost` /
  `--preset iron` keep their single-format restriction.
- Tests: contract checks grew to 118 at the time (H7 plus M29–M36 cover six levels, aliases,
  red stderr bytes, pure JSON stdout, invalid/missing values, `-m all` and
  pairwise paths); `run_param_matrix.ps1` grew to 416 checks.

### `-j` accepts inclusive ranges

- `-j 1-4` now expands to `1,2,3,4`. Previously the parser stopped at `-`, so
  `-j 1-4` only set the first format to 1 and silently left the rest at 1 too.
  Comma-separated counts still work and ranges can be mixed in (`-j 1-3,2`);
  values above the logical core count are still capped and entries beyond the
  chain length are ignored.
- **A short spec carries its last entry on to the remaining formats.** `-j 1-4`
  was giving 1/2/3/4 only to the first four formats and leaving every later
  format at 1, so the long formats in the default chain (FP16/FP32/Dec32/FP64…)
  still drew a single thread row and looked as if `-j` had no effect. Now
  `-j 4` means 4 workers for every format and `-j 1-4` keeps 4 from the fourth
  format onward.
- A descending or truncated spec (`4-1`, `1-`, `1,`, non-numeric) now exits 2 with
  an error instead of silently falling back to the defaults or accepting a
  dangling comma.
- **Fixed dec128 (`FK_BIGDEC`) ULP stepping.** `bigdec_ulp` used to change the
  last digit of the stored shortest-form coefficient, so `addulp` on `1.0`
  jumped to `2`, `subulp` dropped to `0`, and `mululp` multiplied by 2 instead
  of `1 + 10^-33`. It now pads the coefficient to the 34-digit decimal128 grid
  (clamped to the 10^-6176 subnormal quantum) before adding/subtracting one
  true ULP; `1.0` ± 1 ULP is `1.000…001` / `0.999…999`.
- **`--probe boundaries` now rejects `-m all`** (standalone-mode gate matched the
  docs), and **`--lang` rejects anything outside `zh`/`en`** instead of silently
  falling back to Chinese.
- Added `tests/run_param_matrix.ps1` (399 checks at the time: all 17 formats/aliases, all 5
  step modes per format, starts/factors, display/format/bits/lang, controls,
  invalid-argument guards, pairwise/probe/dump/compare/events, `-m all -j`
  expansion/carry-on and live output) and wired it into `run_tests.ps1` step 6b.
- Contract checks grew to 109 at the time: M25 verifies `-j 1-4` on a four-format chain
  produces `workers:[1,2,3,4]`, M26 checks a descending range and a dangling
  comma both exit 2, M27 checks `-j 4` yields `[4,4]`, M28 checks `-j 1-4` on a
  five-format chain yields `[1,2,3,4,4]`.

### `-m all` hard-pins every worker by default

- **Hard pinning is now the default in `-m all`** instead of an opt-in `--pin`.
  Worker k of each format (k starting at 0 inside that format) binds to logical
  core `(base + k) % logical_cores`; `base` is 0 unless `--pin <base>` shifts it
  (an out-of-range base is still exit 2). With the default one worker per format
  every format sits on core 0 and the live core column reads `c00` throughout,
  so the step rate no longer jumps as an unpinned thread migrates between cores.
  Single-format mode is unchanged (`--pin <core>` still opt-in there).
- **Fixed phantom `*` marks on the first live frame**: worker progress slots now
  start with `cpu = -1` (unknown) instead of 0, so a worker that has not yet
  published a snapshot is not reported as a core-mismatch. The startup note
  announcing the pin mapping is always printed, e.g. `强绑核：每格式 worker k →
  逻辑核 (0+k) mod 8，逐线程固定，结束复位`.
- Contract checks grew to 105: M23 verifies the default pin announcement, M24
  checks `-j 2` workers stay on `c00`/`c01` with no `*` mark. Docs, help/error
  wording and `tests/README.md` updated to the new default.

### `-m all` walks one format at a time

- **Changed the `-m all` scheduling model**: formats now run one after another in
  chain order. For each format the chain starts its `-j` workers (1 by default),
  draws the live block while it runs, joins all of them and aggregates the row —
  and only then starts the next format. The default shape is one thread finishing
  one format before the next gets its turn; the wall clock is the sum of the
  per-format times (the default 13-format chain on the reference machine: ~126 ms
  instead of ~76 ms). `-j` still sets workers per format, but those workers only
  run in parallel inside their own format's slot. Behaviour change: earlier builds
  spawned every format's workers at once.
- **The live block names the format that owns the workers**: first line
  `-- 格式 i/N: NAME · K worker（该格式跑完才轮到下一个）`, then one line per thread of
  that format. When the next format has fewer workers, the leftover rows are
  wiped. The announce note now reads "格式逐个串行：…".
- **Fixed a full refresh interval of idle time at the end of every `-m all` run**:
  the render loop used to sleep `-r` ms (1000 ms by default) between polls, so a
  chain whose slowest format took 64 ms reported a 1.002 s wall clock under a TTY
  (76 ms through a pipe). The loop now polls the worker counter in ≤1 ms slices
  and still redraws on the `-r` cadence; a TTY run finishes with the work.
- Contract checks grew to 103: M19/M20 verify the live block names the formats in
  chain order (FP32 before FP16), M21 checks the serial announce note, and M22
  guards the join latency (<900 ms with the default 1000 ms refresh).

### Scheduler control and a real sleep engine

- **`--pin` now works in `-m all`.** The gate that rejected it is gone; worker t of
  the chain binds itself to logical core `(base + t) % logical_cores` and
  `fw_restore_thread_scheduling()` puts the full mask back on exit. An out-of-range
  core is still an error (exit 2). This is a behaviour change: the option used to be
  single-format only. (Superseded above: pinning is now on by default and workers are
  numbered per format as k.)
- **POSIX affinity and priority are implemented instead of stubbed.** The C23 port had
  left `fw_set_thread_affinity` returning `false` on non-Windows and
  `fw_boost_thread_priority` empty. They now use `pthread_setaffinity_np` (with a core
  range check) and `SCHED_BATCH` falling back to `nice(-5)`, mirroring the retired C++
  layer; a refused bind stays silent and surfaces as a `*` in the live block.
- **`fw_sleep_ms` waits on an absolute deadline.** Windows uses a
  `CREATE_WAITABLE_TIMER_HIGH_RESOLUTION` waitable timer (degrading to a plain timer,
  then to `Sleep`) and POSIX uses `clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME)`;
  the last ~1.2 ms spin on `YieldProcessor()`, and delays below 1.2 ms spin outright.
  Measured on the reference machine: `0.5` → 0.502 ms, `1` → 1.002 ms, `2` → 2.010 ms,
  `10` → 10.008 ms per step (previously `Sleep(1)` landed at ~1.4 ms and `Sleep(2)` at
  ~2.5 ms). `fw_sleep_engine()` reports which path is live.

### The concurrent live block is per thread

- `-m all` draws **one line per thread** instead of one per format:
  `[steps] Format wK/N cXX = value elapsed steps/s`. The core column is what the worker
  observed (`GetCurrentProcessorNumber` / `sched_getcpu`), not a copy of the `--pin`
  argument; under `--pin` it shows the target core and appends `*` when the observation
  disagrees.
- Each worker publishes its own `cpu`/`steps`/`elapsed_us`/value snapshot into its
  cache-line-aligned `fw_progress` slot; the render thread is still the only writer to
  stdout, so no locks and no interleaved escapes.
- The block is height-capped via `fw_screen_rows()` — with more threads than room it
  draws `rows-7` lines and ends with `… N more threads not shown`. Cursor-up counts
  therefore stay exact on any terminal.
- Contract checks grew to 99 (I8/I8b/I8c, M12/M13, M17/M18 cover wording, per-thread
  shapes, pinned cores and the remaining `--boost` rejection).

### The repository is now pure C23

The whole tree was rewritten from C++23 to C23. There is no C++ translation unit, no
module interface, and no C++ runtime anywhere in the build graph; the previous C++
sources are archived under `backup/` and are not compiled.

- Every engine module is a C translation unit: `src/fw_num.c` (hand-rolled u128/u256),
  `fw_str.c`, `fw_globals.c`, `fw_bin.c` (FK_BIN / FK_X87 / FK_Q128), `fw_dec.c`
  (FK_DEC / FK_BIGDEC), `fw_dpd.c`, `fw_fmt.c` (registry + dispatch), `fw_walk.c`
  (the single stepping driver), `fw_dump.c`, `fw_cui.c`, `fw_plat.c`, plus `main.c`.
- Public headers are C: `include/fw.h`, `fw_fmt.h`, `fw_str.h`, `fw_dump.h`, `fw_cui.h`,
  `fw_plat.h`.
- `CMakeLists.txt` declares `project(ea_FRDT LANGUAGES C)` with `CMAKE_C_STANDARD 23` and
  aborts with a `FATAL_ERROR` if it sees MSVC. CI builds with `gcc`/`clang` only.

### CI rebuilt around one cross-platform gate

`.github/workflows/ci.yml` is now a four-cell matrix (Linux gcc, Linux clang, MSYS2
clang64, MSYS2 ucrt64/GCC) that runs one shared bash gate, `tests/ci_smoke.sh`,
instead of per-job ad-hoc smoke lines. Each cell does: Release configure+build with
**any `warning:` failing the job**, `--self-test` (1017 checks), one JSON smoke run
per engine class (fp4/f16/x87/dec32/dpd128) asserting `c_std` and the absence of
`cpp_std`, three v2 dumps through `dump_inspect.py` (header+payload CRC, geometry),
the fp128/dec128 exact-model oracles, `cmake --install` + `pkg-config` version and
relocatable-prefix assertions + the standalone `find_package` consumer + `test_capi`,
and the 1 MiB binary red line. The Windows clang64 cell still uploads the binary;
failed cells upload their logs. The workflow also gains `workflow_dispatch`,
`fail-fast: false` and pinned `actions/*@v4`.

Two packaging bugs only a non-Windows consumer would have hit are fixed: the shared
library is `libeafrdt.so` outside Windows (instead of `eafrdt.so`, which `-leafrdt`
could never find), and `eafrdt.pc` now derives its prefix from `${pcfiledir}` with a
platform-correct `Libs`/`Libs.private` pair, so installing to any prefix keeps
pkg-config output valid.

### Added

- **Interactive console layout.** The single-format run now prints a three-part report instead
  of two banner lines and a footer: a header (version, compiler, CPU, logical/physical threads,
  timer source), an `engine` card (format name/token, engine family and record width, bit-field
  split and bias, max finite and min subnormal, significand or digit budget, start value with its
  bit pattern, factor with the raw double, timeout/refresh/delay), and a `summary` card (grouped
  step count, exit reason, final value, wall clock with throughput, `--sample-window` peak rate,
  dump path/size/geometry). The live line gained `steps/total`, a rate column and a percent
  indicator (the total half only when `--steps` fixes a budget); the historical
  `TOTAL <n> steps · <reason> · wall <t>` footer stays the last line, so `-q` and the contract
  checks are unchanged. `-m all` tables gained an `engine` column, a per-format `steps/s`
  column, a `total` row and a wall-clock/aggregate-rate footnote; `--pairwise` and
  `--probe boundaries` use the same column shape. `-q`, `--json`, `--dump` and
  `--dump-events` keep the terse output.
- **`-m all` live block.** On a terminal the concurrent run now draws one line per format
  (grouped step total across that format's workers, current value with the bit pattern under
  `--showbits`, longest-chain elapsed, steps/s, plus `elapsed / cap  percent` when `-t` is set)
  and redraws it in place every `--refresh` ms (1000 by default) using ANSI cursor-up, then
  erases the block and writes the table where it stood. `_Atomic` counters plus a seqlock-guarded
  value snapshot were added to `fw_progress` (`fw_progress_read`), published from
  `fw_walk_format_prog`; only the main thread renders, so no worker ever touches stdout. With
  stdout redirected the block stays off, the notice says so, and no cursor control bytes appear.
  `tests/verify_cli_contract.ps1` section M gained 5 checks (95 total) covering the live line,
  its value, the surviving table, and the redirected path. `EAFRDT_LIVE=0|1` overrides the
  terminal test (off on a TTY, on through a pipe) for recordings and for the contract test.
- **`-m all` announces itself before working.** The banner, section header and column
  header now print before the first thread starts, with a `started N workers; this mode has
  no live line` note; previously every line was emitted after the last join, so a chain with
  `delay_ms` set looked like a dead process (and Ctrl+C leaves nothing, since the SIGINT path
  `_Exit`s without flushing). Rows and the totals row still arrive at the end.
- **`tests/verify_cli_contract.ps1` section M** (11 checks, 90 total): locks the engine card,
  the throughput column, the summary card, the start bit pattern, `-q` suppressing both cards
  while keeping the footer, and an unaffected `-m all --json` shape.
- **Library packaging.** `libeafrdt` is now installable and consumable: `cmake --install`
  places `include/c_api.h`, `bin/libeafrdt.dll`, `lib/liblibeafrdt.dll.a`,
  `lib/cmake/eafrdt/*.cmake` and `lib/pkgconfig/eafrdt.pc`; consumers use
  `find_package(eafrdt 1.0 REQUIRED)` + `eafrdt::eafrdt`, a raw `-llibeafrdt` link, or
  pkg-config.
- **C ABI growth** (append-only): `eafrdt_format_count`, `eafrdt_format_token`,
  `eafrdt_format_name`, `eafrdt_format_bytes`, `eafrdt_format_by_token`, and the
  `EAFRDT_VERSION_{MAJOR,MINOR,PATCH,STRING}` macros. `eafrdt_walk` now serialises
  concurrent callers with a Win32 critical section instead of racing on process-wide
  reporting state.
- **`examples/`**: `eafrdt-consumer` example plus a standalone CMake project that builds
  it against an installed prefix, so the packaging path is demonstrable outside the tree.
- **`tests/verify_parity.ps1`**: differential regression against the retired C++ binary —
  17 formats' steps/reason/final_value, v2 dump payloads at `--steps 200`, and the tf32
  tight 3-byte packed payload.
- **`tests/oracle_fp128.py`, `tests/oracle_dec128.py`**: exact-model oracles (112-bit
  binary RNE, 34-digit decimal RNE) used as the authority for the two formats where the
  retired binary is itself wrong.
- `tests/run_tests.ps1` step 8: configure → build → install into a throwaway prefix →
  standalone `find_package` consumer → run.

### Fixed

- **Decimal `-a min-normal` / `-a max-finite` / `-s` were silently ignored.** `start_of()` in
  `main.c` handled FK_BIN / FK_X87 / FK_Q128 explicitly and sent FK_DEC / FK_BIGDEC / FK_DPD to
  `fw_val_from_double(1.0)`, so every decimal boundary start walked from 1.0 instead of the
  requested boundary. All three families now build the real boundaries (sig nines at `emax`;
  `1` followed by `sig-1` zeros at `1-emax-(sig-1)`; a lone `1` for the minimum subnormal).
- **DPD underflow keyed on the last digit's exponent.** `dpd_mul` compared `exp` (exponent of the
  least significant digit) with `1-emax`, so a min-normal start (`10^(1-emax)`, `exp = 1-emax-(sig-1)`)
  collapsed to zero on the first step. It now compares the leading digit's exponent, matching
  `dec_mul`: dec32/dpd32 and dec64/dpd64 min-normal walks agree again (22,326 and 89,301 steps).
- **dec128 (BID) underflow had the same defect.** `bigdec_mul` tested `exp < -6143` with the
  least-significant-digit exponent, so min-normal collapsed immediately; it now tests
  `exp + nd - 1`, and dec128/dpd128 min-normal agree at 1,428,809 steps.
- **u256 multiply carry.** `fw_u256_mul` folded three addends with a two-indicator carry
  test that over-counts by one when `r + plo` wraps; `fw_u256_mul128` had the same shape.
  This misplaced the low mantissa bits of fp128 products (+1 ulp on most steps). Both are
  rewritten with exact carry chains.
- **dec128 (BID) exponent.** `bigdec_bits` right-padded the coefficient to 34 digits but
  kept the exponent, so the encoded value gained a factor of `10^pad`; the pad is now
  subtracted from the exponent field.
- **dec128 (BID) rounding.** `bigdec_mul` rounded digit-by-digit from the right (double
  rounding, no sticky bit). It now rounds once at the 34-digit boundary with a sticky bit
  and round-half-to-even.
- **`-m all --jobs` was inert.** `run_all` started exactly one thread per chain format and
  only echoed `jobs[]` into the JSON; `-j` never changed the work done. It now starts
  `jobs[i]` threads for chain format `i` (`sum(jobs)` threads in total) and merges per
  format after join: steps summed, `elapsed_ms` taken from the slowest worker, `reason`
  and final value from the worker with the most steps. `--only dpd64 -j 2` now doubles the
  step total (89,534 vs 44,767).
- **`-m all --loop` was ignored.** `-l N` now repeats the whole chain N times and
  accumulates the steps (`--only f32 -l 3` = 13,443 = 3 × 4,481). `-l -1` is rejected in
  this mode with exit 2 and a bilingual error: the concurrent chain has no interruptible
  monitor loop, and the timeout is counted per walk.
- **The confirmation gate did nothing.** The guard was
  `if (!quiet) { if (!assume_yes && !kbhit()) { /* proceed */ } }`, so `-y` had no effect
  and the prompt never waited for input. `run_all` now gates only on a real terminal
  (`fw_stdin_is_tty()`: `_isatty` on Windows, `isatty` on POSIX), waits up to 10 s for `y`,
  and otherwise prints `cancelled` and exits 1. Piped stdin (`'' | ea-FRDT ...`) never
  blocks, so the test scripts stay non-interactive.
- **Progress-mirror race in `-m all`.** Non-live workers wrote the process-wide
  `g_result.cur_value` / `cur_steps` / `cur_elapsed_ms` every 256 steps from up to 13
  threads at once. A new `bool g_progress_mirror` (declared in `include/fw.h`, defined
  true in `src/fw_globals.c`) is cleared by `run_all`, so the mirror now only runs in
  single-format walks.
- **`system.compiler` was hardcoded.** The fallback for a hand build was the literal
  `"gcc"`, so a clang binary reported `gcc`. It now derives `Clang <major>.<minor>.<patch>`
  from `__clang__` and `GCC <major>.<minor>.<patch>` from `__GNUC__`, while CMake keeps
  injecting `CMAKE_C_COMPILER_ID` plus version. Verified: clang 23.1.3 and gcc 16.2.0
  builds each report themselves.
- **`dump_inspect.py` could not name reason 6.** A `--steps`-capped run stores
  `reason=6` (`fixed`); the inspector printed `? (0x06)` because its name table
  stopped at 5. The table now includes `fixed`, and the schema table in
  `docs/IMPLEMENTATION_{EN,CN}.md` lists code 6.
- **`fw_str.c` used `errno` without `<errno.h>`.** MSYS2 headers pulled it in
  transitively, glibc does not, so the Linux cells failed to compile.
- **`fw_plat.c` built with `-Wunused-variable` on POSIX.** `g_priority_applied` is now
  Win32-only, matching the only code that uses it.
- **`-Wmaybe-uninitialized` on the CPUID brand read.** GCC 16 at `-O3` cannot prove the
  `__get_cpuid` outputs are written; `eax/ebx/ecx/edx` are initialised to 0.
- **libm was not linked outside Windows.** `pow`/`floor`/`log10` resolve through msvcrt
  on MSYS2 but live in `libm` on glibc; CMake links `m` on UNIX and `eafrdt.pc` carries
  `-lm` in `Libs.private`.
- **The Windows CI cells built the wrong toolchain.** MSYS2 puts `/usr/bin` first, so
  `cc` and `cmake` resolved to MSYS-native tools (msys-2.0.dll, POSIX path semantics)
  and produced an MSYS binary. Each cell now installs `mingw-w64-*-x86_64-{clang,gcc,
  cmake,ninja,python}` and is driven by `/<msystem>/bin` first on `PATH`, with the
  compiler, the install prefix and the consumer's `CMAKE_PREFIX_PATH` handed to CMake
  in the form its flavour expects (`D:/…` for native cmake via an initial-cache file,
  POSIX for MSYS cmake). The gate prints the resolved `cc`, `cmake` and path form.
- **Stale "native path" wording.** f16/f32/f64 are `FK_BIN` integer simulations like
  the rest; the format tables, FAQ and testing notes that still called them "native"
  (README, PARAMETERS, IMPLEMENTATION, TESTING_DISHONESTY) were corrected, and
  `tests/run_format_matrix.ps1` labels that engine class `fk-bin`.
- **README install layout.** It listed `lib/libeafrdt.dll.a`; the file CMake actually
  installs is `lib/liblibeafrdt.dll.a` (the `-llibeafrdt` link line was already right).

### Changed

- JSON `system` block reports `c_std:"c23"` instead of `cpp_std:"c23"`.
- fp128 dump payloads now differ from the retired C++ binary on 678 of 3184 bytes at
  `--steps 200`: that binary carries the same u256 carry defect, and the C tree matches an
  exact 112-bit RNE model on 199/199 records. Every other format (16 of 17) is still
  byte-identical to it.
- `-j/--jobs` now means **workers per chain format**, positionally: `-j 4` gives the first
  chain format four threads and leaves the rest at one, `-j 1,2,4` sets them in order,
  values below 1 become 1 and values above the logical-core count are clamped to it. It
  does not pin threads; core pinning is `--pin`, single-format only.
- Ctrl+C is now immediate. The SIGINT handler calls `fw_teardown_on_exit()` (restores the
  timer resolution and terminal mode) and then `_Exit(130)`, instead of setting a flag for
  a graceful bilingual exit. The `sigint` reason token is gone and an interrupted run
  prints no summary and writes no result record. `fw_kbhit()` on POSIX now polls with
  `select()` instead of always returning false.

### Removed

- `KNOWN_ISSUES.md` — private maintenance log (stale `21f2e34` baseline, decision notes).
  Its still-live items are covered by `CHANGELOG.md` and `docs/RISKS_*.md`.
- `tests/PARAM_MATRIX_BUG_REPORT.md` — one-off C++23-era parameter-matrix defect list.
  The B1-B7 fixes it located are recorded in `CHANGELOG.md` and locked by
  `tests/verify_cli_contract.ps1`.

### Added (earlier entries, C++ tree)
- `--compare <file>`: read-only single-format baseline anchor; locates the last record with `"format":"<token>"`, compares the deterministic steps (decimal string) and exit reason, prints `[compare] ... MISMATCH ...` only on `stderr`, keeps the exit code unchanged, and records a `baseline_compare` object in the single-format JSON.
- W2 opt-in switches, all default-off and none altering the natural-termination step baseline:
  - `--steps <N>`: stop after exactly N steps with reason `fixed` and `params.fixed_steps`; complements the wall-clock `-t` timeout; non-integer or out-of-range values exit 2.
  - `--pin <core>` / `--boost` (single format only): bind the calling thread to one logical core and/or raise thread priority; rejected with exit 2 under `-m all`; a RAII guard restores full affinity and normal priority on every exit path; a capability absent on a platform degrades to a no-op rather than failing.
  - `--dump-events <file>` (single format only): JSONL trace with one `start` record and one `exit` record (reason, steps, escaped value, elapsed_ms); opening the file implies quiet output.
  - `--self-test`: runs pure-logic checks before any stress run — CRC-32/IEEE known vectors, DPD `encode3/decode3` round-trip for 0..999, BID codec packed bit-width and sign/exponent metadata, hex number parsing, and control-character sanitization — then prints `CHECKS=n FAILS=n` and exits.
- W3 opt-in switches, all default-off, none altering the natural-termination step baseline, and never adding a new exit-reason enum:
  - `--max-seconds <s>`: independent wall-clock hard cap; expiry maps to the existing `reason=timeout`; smallest positive cap among `-t` and this one wins; `0` = off.
  - `--preset iron` (alias `--iron`, single format only): enables `--boost` and applies a 60 s default wall cap when `--max-seconds` is not given; it never auto-pins; it reads no temperature sensor and performs no automatic throttling, emitting only a `[iron]` advisory on stderr; rejected under `-m all` (exit 2); JSON `params` records `preset` and `max_seconds`.
  - `--pairwise <A,B>` (alias `--crosscheck`): standalone same-start compare over the minimal whitelist `dec32,dpd32` / `dec64,dpd64` / `f32,tf32`, reporting `MATCH`/`DIFF` on steps and reason; mutually exclusive with the walk/concurrency/dump/scheduling switches (exit 2); `--json` emits `mode=pairwise`, `match`, `engines[]`.
  - `--sample-window <ms>`: quiet/JSON-only per-wall-clock-window steps/s segments summarized as `min`/`avg`/`p95`/`max` in the optional JSON `throughput` object; off by default, in which case the default JSON shape omits the block; no histogram.
  - `--probe boundaries`: standalone fixed-32-step batch table of 8 quick formats × 4 boundary starts (`default`/`min-normal`/`max-finite`/`subnormal`); `--json` emits `mode=probe`, `target=boundaries`, `cells[]` (8×4=32); it never runs the natural-termination walk.
- `tests/verify_cli_contract.ps1`: CLI contract assertion suite (groups A–L, 77 checks) wired into `run_tests.ps1`, covering mode guards, pure-JSON stdout, stderr-only warnings, dump active bits, help drift, and the W2/W3 opt-in behaviors (fixed steps, pin/boost, events, iron/max-seconds, pairwise, sample-window, probe).
- Scheduling resources are reset deterministically between runs: the high-resolution timer uses a ref-counted pair, and thread affinity/priority are restored on exit instead of leaking state.

### Changed (earlier entries)
- Single-format and `-m all` JSON expose an expanded `system` block: `hardware_threads`, `physical_threads`, `hires_timer`, `affinity`, `compiler` (selected from `__clang__`/`__GNUC__`), and `cpp_std`.
- x87 dump record uses a fixed 16-byte slot (10 valid bytes + 6 zero padding); the earlier v1.0.6 note about a 10-byte record described the pre-widening behavior and is retained as history.
- Diagnostic warnings (slow-engine level, critical warnings) are emitted on `stderr`; the interactive confirmation prompt remains on `stdout`, so `--json` stdout stays a single pure JSON object with no ANSI warning prefix.
- `--dump-packed`: the v2 header active bit at `0x0B` is set only when a record actually shrinks; native whole-width formats keep it 0 while tight formats such as tf32 (3B < 4B) set it 1.
- Help page `-m all` entry states the real default chain (13 of 17 formats; DPD32/64/128 and dec128 join only via `--only`), matching `runner.h` and the docs instead of the stale "17 formats" claim.

### Fixed (earlier entries)
- Single-format mode rejects `-l/--loop`, `--only`, and `-j/--jobs` with exit code 2 and a bilingual error instead of silently accepting them; outside `-m all` the JSON `loop` field always reports the honest value 1.
- Native `-a min-normal` starts from the IEEE minimum normalized positive value (binary16 `2^-14`; f32/f64 `std::numeric_limits<T>::min()`) rather than `denorm_min()`, removing the immediate identity/short stop; the start tag is now `min-normal`.
- New `-y/--yes` skips the interactive critical-warning confirmation for non-interactive/CI use; a cancelled `-m all` run now exits 1 (was 0) so a cancellation is never read as success in automation.
- Engineering (`eng`) display falls back to scientific notation when the normalized mantissa underflows to infinity, preventing a broken `infe-324` string; quiet mode no longer calls `slow_update()` on exit, preserving the true terminal value such as the underflow result `"0"`.
- `tests/run_tests.ps1` resolves a real `python`/`python3` executable by scanning `PATH` directly and ignoring same-name aliases/functions whose `Source` is empty, so the runner reaches both strict verifiers in MSYS2 Clang environments.
- Options given without the positional `delay_ms` now report `error: missing positional delay_ms` on `stderr` and exit 2; the help page is no longer reprinted for what is a usage error.
- An invalid `-m` value can no longer produce a machine record: rejection paths disable the atexit single-format JSON shell (and discard an early `--dump` stub), so `--json -m foo 0` prints one `stderr` error, no stdout, exit 2.
- Single-format runs close with one `TOTAL <n> steps · <reason> · wall <t>` footer: `-q` prints that line instead of nothing, the `--dump`/`--dump-events` implicit-quiet runs get the same closing line, and `--json` output stays a pure single object.
- DPD32/64/128 now honour `--steps N` and `--max-seconds` exactly like the shared driver (the hand-written DPD loop previously walked to overflow and ignored the cap), and emit the same footer; natural-termination step counts are unchanged.
- `-m all` summary is easier to read: the per-worker wall clock moved into the section subtitle instead of repeating on every row, sections are separated by a blank line, `identity->stop` rows carry a `†` with one "start is a fixed point" footnote (FP4/FP6/FP8), and the final line now reports `steps · workers × formats · wall · rate`.
- `-m all --json` gains a `formats[]` aggregate next to `workers[]`: per-format `steps`, `reason`, `elapsed_min_ms`/`elapsed_max_ms`, `steps_consistent` across workers and `start_is_fixed_point`, sourced from the same results the table prints.
- The documented long alias `--mode` is accepted and behaves exactly like `-m`; previously the parser only matched `-m`, so help and PARAMETERS advertised an option that exited 2 with "cannot parse argument".
- CMake target and CI artifact renamed from `float_inf_walk` to `ea-FRDT`; the project name is `ea_FRDT`. Build commands in the docs, CI smoke tests and issue templates follow the new name; the source file `src/float_inf_walk.cpp` keeps its path.

## v1.0.6 (2026-11-03)

### Added
- Dump schema v2: fixed 256-byte header (magic `EAFRDT2`, version, format id, endian, total steps, record size, flags, CPU brand hash, DPD128 step interval); header CRC-32 at `0x10` and payload CRC-32/IEEE at `0xE0`; explicit payload bytes / record count / record size; format, step mode, start kind/value, exit reason, and a run snapshot (timestamp, elapsed, timeout, loops, delay). `--dump` applies to single-format mode only; `-m all` writes only a flags bit2=empty stub with no records.
- `--dump-raw` / `--dump-no-header`: emit the continuous raw bit stream from offset 0 without the 256-byte header (single format only).
- `dump_inspect.py`: header interpreter, full 256-byte hex dump with every field decoded, exit codes 0/1/2/3, recomputation of both CRCs and record geometry, tolerant of legacy or non-dump files.
- `UInt128` derived from `UInt256` (`w[2]`, `mul64`, `div10`).
- `-q` now suppresses live/finish output uniformly for every single-format engine; `--json` and `--dump` imply quiet as well.
- DPD coefficient path: fixed-length symmetric pack/unpack declet sub-unit; startup runs a real pack→unpack round-trip self-check, replacing the former hardcoded placeholder `OK` (long-standing debt #28 closed).
- Release build regression verified under `-Oz -flto=thin -ffunction-sections -fdata-sections -Wl,--gc-sections -static` (≈0.6 MB stripped static Windows binary).

### Changed
- Modular refactor: the 17 formats moved to dedicated headers under `include/formats/`, with shared logic extracted into `engine_*.h` modules (`engine_sim`, `engine_native`, `engine_bid_codec`, `engine_decnum`, `engine_dpd_codec`, `engine_dpd`).
- `--dump-endian` unified across all formats; self-written paths no longer reverse endian logic.
- Repository hygiene: stray runtime log removed, orphan experiment header deleted, deterministic byte-order/raw round-trip regressions pinned under `tests/` with a unified coverage matrix; Markdown docs corrected to current source facts and paired CN/EN.
- libeafrdt documentation records that native f32/f64 use hardware `float`/`double` and match the CLI X102 walk exactly (f32=4481, f64=35843, both overflow); module declaration surface (`eafrdt.cppm`) synced with `eafrdt.h`.

### Fixed
- `step_subulp` subnormal branch: no longer wraps the mantissa back to all-ones when already at emin.
- x87 dump record width is 10 bytes (not 16); JSON subulp label and `step_name` SUB_ULP case corrected.
- DPD step title wording unified and timeout exit reason corrected.
- CI `__cpuid` cross-platformized so Linux g++/clang++ build succeeds.
- Benign compiler warnings silenced under `-Wall -Wextra` without any algorithm, count, or ABI change; CI wording corrected to reflect that the workflow sets no `-Werror` (warnings do not fail the job).
- libeafrdt: unused static `dpd_encode3` codec marked `[[maybe_unused]]`; archive rebuilds warning-free with unchanged smoke counts.

### Removed
- `-g mululp-down` was removed. Valid step modes are `x1.02` (default), `mululp`, `addulp`, `subulp`.

## v1.0.3 (2026-10-29)

### Added
- `-g subulp`: subtract 1 ULP per step.
- `-g mululp-down`: multiply by `(1 - 1ULP)` per step.
- `-a min` now starts from smallest subnormal (not min-normal).

### Fixed
- Self-written formats min-normal: exp was hardcoded `1`, now `emin(f)`.
- Self-written formats max-finite: man was `(1<<M)-1`, now `(1<<(M+1))-1` (Q1.f implicit leading bit).
- FP128 max-finite: lo was `0`, now `~0ULL` (112-bit mantissa all ones).
- Subnormal biased exponent displays as all-zero bits in hex/bin/dump.
- Native f16/f32 min: `numeric_limits::denorm_min()` returns 0 on this clang, hardcoded correct values.
- DPD min: exp10 was `-bias` (below emin), now `emin = 1 - emax`; underflow check uses `top_exp` not raw `exp10`.

### Removed
- `--dump-align` parameter: each format decides its own record width (fp4/fp6/fp8=1B, x87/fp128=16B, etc.).

## v1.0.1 (2026-10-29)

### Added
- `--json` output mode: machine-readable JSON for benchmark/eval media. One JSON object with format, steps, elapsed_ms, steps_per_sec, reason, final_value, params, system info, timestamp.
- `--dump <file>`: binary-serialize every step's raw bytes to a file.
- `--dump-align <1|2|4|8|16>`: record alignment for binary dump.
- libeafrdt: standalone static library with C ABI (extern "C"), UInt256-only, no `__int128` in x87/q128 paths.
- C++23 module interface (`eafrdt.cppm`) for the static library.
- Symbols stripped from release binary to reduce AV false positives (~615KB).

### Fixed
- `bid128_from_double` / `bid128_mul`: correctly parse 34-digit decimal coefficient, normalize to 10^34 boundary (dec128 step count now 715048, within 0.07% of reference).
- Branch protection on `main`: CI must pass, 1 approving review required.

## 1.0-deta1 (2026-10-28)

First public beta release.

### Added
- 17 floating-point formats: FP4, FP6, FP8 E4M3, FP8 E5M2, FP16, BF16, TF32, FP32, Dec32[BID], DPD32, FP64, Dec64[BID], DPD64, x87, FP128, Dec128[BID], DPD128.
- 5 stepping modes: multiply by factor, multiply by 1+1 ULP, add 1 ULP, descend from max-finite, ascend from min-normal.
- Concurrent mode (`-m all`): per-core workers, cache-line isolated, Windows affinity pinning.
- Hand-rolled UInt256 big-integer arithmetic for Dec128 (no `__int128` dependency).
- Pure software x87 (80-bit) and FP128 (112-bit) simulation (no libquadmath, no `long double`).
- DPD (densely packed decimal) independent header with lookup-table codec.
- Bilingual UI (zh/en).
- Safety guards: DoS protection for infinite loops, factor validation, DPD/dec128 confirmation prompts.
- Static Windows x86_64 release binary.
- CI: GCC and Clang build on Ubuntu with smoke tests.
