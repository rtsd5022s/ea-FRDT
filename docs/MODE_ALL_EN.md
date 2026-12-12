# Concurrent mode (`-m all`, multithreaded)

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.

## What concurrent mode is

`-m all` walks several formats at the same time, one thread per format, so any core can be used and the wall-clock time is set by the slowest format instead of the sum of all of them. It is a throughput mode: each format still performs exactly the same single-format walk it would perform alone.

```
ea-FRDT 0 -m all                 # default 13-format chain
ea-FRDT 0 -m all --only f32,dec32 -j 1,3
ea-FRDT 0 -m all -l 3 -q --json
```

## The default chain (13 of 17)

`src/main.c: default_chain()` uses the fixed order

```
0 FP4, 1 FP6, 2 FP8-E4M3, 3 FP8-E5M2, 4 FP16, 5 BF16, 6 TF32,
7 FP32, 8 Dec32, 10 FP64, 11 Dec64, 13 x87, 14 FP128
```

It deliberately omits DPD32 (9), DPD64 (12), Dec128 (15) and DPD128 (16) — the three slowest decimal paths plus the heaviest BID format. `--only` takes a comma-separated token list and replaces the chain entirely, in the order given:

```
ea-FRDT 0 -m all --only dpd32,dpd64,dpd128,f32
```

Unknown tokens abort with exit code 2 and an empty stdout. Aliases (`fp8-e4m3`, `e4m3`, `decimal32`, `dpd-dec64`, …) resolve through the same registry the single-format mode uses.

## Threads per format: `-j/--jobs`

`-j` gives the worker count **per format**, in chain order, capped at the logical core count:

| Spec | Chain `f32,dec32` |
|---|---|
| (absent) | 1, 1 |
| `-j 3` | 3, 1 |
| `-j 1,3` | 1, 3 |
| `-j 0` | 1, 1 (non-positive values fall back to 1) |

Workers of the same format run the **same deterministic walk**; their step counts therefore agree, and the row shows the sum, which is the amount of work actually done:

```
$ ea-FRDT 0 -m all --only dpd64 -j 1 --json   → "steps":44767,  "workers":[1]
$ ea-FRDT 0 -m all --only dpd64 -j 2 --json   → "steps":89534,  "workers":[2]
```

That makes `-j` a way to measure how the same algorithm scales across cores, not a way to make one walk finish faster.

## Worker state

```c
typedef struct {
    const fw_fmt *f;
    fw_val start, fac;      /* by-value copies */
    fw_step_mode sm;
    double delay_ms;
    bool live;
    int slot;               /* index of the format row */
    fw_result res;          /* 288 bytes, single writer */
} worker_arg;
```

`args[]` is a `calloc` block of `sum(jobs)` entries; each thread receives a pointer to its own entry. Nothing is shared between workers: no counter, no string buffer, no output handle. That is why there is no mutex, no atomic and no cache-line-aligned slot in this mode — the cheapest synchronisation is none.

The process-global progress mirror `g_result` is turned off for the whole run (`g_progress_mirror = false`): with N threads there is no single owner, so no worker renders or writes it. Progress rendering happens only in single-format live mode.

After `fw_thread_join` on every worker, the main thread aggregates per row:

- `steps` = sum over that format's workers (u128 addition, no overflow risk);
- `elapsed_ms` = maximum single-walk time among them;
- `reason` and `final_value` = taken from the worker that ran the most steps.

## Loops: `-l N`

`-l N` repeats the **whole chain** N times, sequentially; each pass spawns the workers again and the row steps accumulate:

```
$ ea-FRDT 0 -m all --only f32 -l 3 -q --json  → "steps":13443   (3 × 4481)
```

`-l -1` (endless) is **rejected** in this mode with exit code 2: there is no monitor loop to interrupt, and the per-walk timeout restarts every pass, so an endless chain would never end on its own. Use a finite `-l N` or a `-t` cap in single-format mode.

Thread creation costs roughly 0.17 ms per worker, which is negligible for the heavy formats and dominant for the 16-step ones. Do not use `-l` to "benchmark" fp4.

## Timeout

`-t/--timeout` and `--max-seconds` are read once per walk (`wall_cap_seconds()`): when either expires, that walk stops with reason `timeout`. Because each pass creates fresh walks, the cap applies per pass, not to the whole `-l N` run.

## Warnings and the confirmation gate

Heavy chains print a warning to stderr before starting:

- level-2 red `[!!!]` — the chain contains DPD32/64/128 or Dec128 (software decimal arithmetic);
- level-1 yellow `[!]` — factor below `1e-10` (the step count may be enormous).

On an **interactive terminal** (`stdin` is a TTY) and without `-y`, the tool then waits up to 10 s for `y`:

```
10 秒内按 y 继续，其他键或超时取消
```

Anything else — another key, or no key — prints `已取消` / `cancelled` and exits **1** without starting a worker. `-y/--yes` skips the prompt, and so does `-q/--quiet`; when stdin is a pipe or a file (CI, `|`, `< /dev/null`), the gate is skipped automatically so nothing can block a script. Warnings themselves are never suppressed by `-q` — they stay on stderr while stdout remains machine-readable.

## What this mode refuses

| Option | Why |
|---|---|
| `--pin <core>` | a chain has many workers; hand-pinning one core is meaningless |
| `--boost` / `--preset iron` | per-process scheduling tweaks belong to single-format runs |
| `--dump-events <jsonl>` | one event stream cannot carry N interleaved walks |
| `--dump-raw` | record widths differ per format; the file is discarded with a note |
| `-l -1` | no monitor to interrupt |

`--dump <file>` is accepted but writes only the 256-byte schema-v2 header (record count 0) plus a note: records of different widths cannot be interleaved in one stream. Use single-format mode for record-level dumps.

All rejections happen before any thread starts, print to stderr and exit 2 with an empty stdout.

## Output

Human table (default), one row per format, closed by a `total` row and a wall-clock footnote:

```
== -m all concurrent walk ==
format     engine                steps  elapsed_ms    steps/s  reason         final_value
FP32       FK_BIN                  630    1000.926        629  timeout        261.880500e3
Dec32[BID] FK_DEC                  637    1000.922        636  timeout        300.823100e+3
total      -                     1,267    1005.865      1.3 K  -              -
wall 1.006 s · 1,267 steps · 1.00 workers/format · 1 pass(es)
```

Step counts are grouped in threes; `elapsed_ms` is the longest chain of that format, `steps/s` is recomputed from that format's steps over its own elapsed time; the totals row sums the formats and reports process wall clock, and the footnote adds the workers/format ratio and pass count. `-q` prints no table at all (`--json` likewise emits no table).

The banner and the `== -m all concurrent walk ==` header are printed **before** any thread starts, followed by a "started N workers; the live block refreshes every X ms" note.

When `stdout` is a terminal, a live block takes over immediately: one line per format, redrawn in place with an ANSI cursor-up plus `\r\033[K`, at the `-r/--refresh` cadence (1000 ms by default):

```
[              15] FP16        = 1.335938e0                 288.378 ms          52 steps/s
[           2,047] Dec32[BID]  = 300.823100e+3              1.002 s             636 steps/s
```

The bracket holds that format's step total across all workers (thousands grouping), the value follows `=` (with the bit pattern appended under `--showbits`), then the longest chain's elapsed time and the format's step rate; with `-t/--timeout` a `elapsed / cap  percent` tail is added. The step total is not known in advance, so there is no `done/total` counter and no percent progress like the single-format line has.

When every walk finishes the block is erased and the table is written where it stood (header + rows + totals + footnote). With `stdout` redirected (pipe, file, CI log) the block stays off and the earlier shape applies — header first, rows at the end — announced by a `stdout is not a terminal, live block off` note, and the output carries no cursor control sequences. `-q` drops both the block and the table, as does `--json`.

The switch can be overridden: `EAFRDT_LIVE=1` draws the block even into a pipe (so tests can inspect it), `EAFRDT_LIVE=0` keeps it off even on a terminal (clean logs and screen recordings). Neither has any effect under `--json` or `-q`.

`--json` (machine readable, one line, no table):

```json
{"tool":"ea-FRDT","version":"1.0.6","mode":"all","wall_ms":7.227,
 "system":{"hardware_threads":8,"physical_threads":4,"hires_timer":true,
           "affinity":true,"compiler":"gcc","c_std":"c23","cpu":"..."},
 "total_steps":15776,"overall_rate":2182538.4,
 "formats":[{"format":"FP32","steps":4481,"reason":"overflow","elapsed_ms":0.547}, ...],
 "workers":[1,1,1]}
```

`overall_rate` is `total_steps / wall`; `workers` mirrors the effective `-j` spec after the core cap.

## Reading the numbers

- **wall** is set by the slowest row, so adding formats can be nearly free while adding workers to the slowest format is what actually helps.
- **`elapsed_ms` per row** is one walk, not the wall — comparing it with `wall` shows how much overlap there was.
- Hyperthreads share execution units: `-j 2` on a 4C/8T machine gives roughly 1.5–2× the steps of `-j 1`, not 2× guaranteed.
- The tool does not report GFLOPS and does not measure the FPU: every format except the initial conversion is integer arithmetic.
- Background load, thermal throttling, and the OS scheduler all move these numbers; the structural facts (which format is slowest) do not.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | every walk finished and the table/JSON was written |
| 1 | `cancelled` at the confirmation gate |
| 2 | invalid option combination or unknown format |
