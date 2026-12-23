# Dynamic worker-pool mode (`-m all`)

> **Status (2026-10):** this repository is a pure C23 implementation — 12 C translation units, no C++ source, no C++ runtime. The old C++23 tree is archived under `backup/` and excluded from builds. Build, layout and library usage: root `README.md`, `CHANGELOG.md`, `libeafrdt/README.md`.

## Scheduling model

`-m all` runs a **dynamic task worker pool**:

- Every format in the chain gets `-j` task copies (one full single-threaded walk of that format, bit-identical to single-format mode); default `-j ALL` = all logical-core copies per format.
- Tasks enter one global queue format-major. Pool size = `min(total tasks, logical cores)`; every pool thread is hard-pinned to one logical core.
- A thread claims one format task, runs it to completion, and immediately claims the next task. It **never waits for other formats or other threads** — there is no format barrier. Different threads may therefore run different formats, or multiple copies of the same format, at the same time.
- `steps` is the sum over all tasks; `elapsed_ms` is the longest single walk of that format.

```
ea-FRDT 0 -m all                 # default 13-format chain, -j ALL, dynamic pool
ea-FRDT 0 -m all --only f32,dec32 -j 1,3
ea-FRDT 0 -m all --only f32,f64 -j 4 --sleep 100 --thread-summary
ea-FRDT 0 -m all -l 3 -q --json
```

## Default chain (13 of 17)

`default_chain()` order: `0 FP4, 1 FP6, 2 FP8-E4M3, 3 FP8-E5M2, 4 FP16, 5 BF16, 6 TF32, 7 FP32, 8 Dec32, 10 FP64, 11 Dec64, 13 x87, 14 FP128`. DPD32/64/128 and Dec128 are skipped; `--only` replaces the chain in order, deduplicates tokens, and exits 2 with empty stdout on unknown tokens.

## Tasks per format: `-j/--jobs`

- Omitted = `ALL` = all logical cores; `-j all` (case-insensitive) is equivalent and can be mixed (`all,2`);
- comma list `1,3`; inclusive range `1-4` = `1,2,3,4`; mixed `1-3,2`;
- a short spec carries its last entry to the remaining formats (`-j 4` = four copies each; `-j 1-4` = 1/2/3/4 then 4);
- `0` becomes 1; values above logical cores are capped; empty, negative, descending/truncated ranges and malformed tails exit 2.

| Spec | Actual tasks for chain `f32,dec32` |
|---|---|
| omitted / `all` | logical_cores, logical_cores |
| `-j 3` | 3, 3 (last carries on) |
| `-j 4` | 4, 4 |
| `-j 1,3` | 1, 3 |
| `-j 1-2` | 1, 2 |
| `-j 0` | 1, 1 |

Copies of a format run the same deterministic walk, so their steps are identical and the table sums them; default `ALL` therefore multiplies total steps by the logical-core count while wall time is governed by the task queue and core count.

## Task state and thread safety

Each task owns its `fw_progress` and `fw_result`; each pool thread writes only its current task and its own local totals. The queue cursor and remaining count are atomics; progress publication uses a `seq` even/odd guard. After join the main thread aggregates per format: `steps` (u128 sum), max `elapsed_ms`, and the `reason`/`final_value` of the task with the most steps. Concurrent `--sample-window` pushes are serialized with an atomic spin lock in `fw_rate_push`.

## Process sleep: `--sleep/--sleep-ms/--process-sleep`

Explicit pause between tasks (before claiming the next task, while the queue still has work):

- default `system` (also `auto`/`default`) = system scheduling, no extra pause; JSON `process_sleep_ms` is `0`;
- numeric milliseconds are clamped to **10..1000 ms**; negative/non-numeric exits 2;
- `-m all` only; passing it in single-format mode exits 2.

## Per-thread summary: `--thread-summary`

Aliases `--threads-summary`, `--show-threads`, `--per-thread`. When enabled:

- human output appends a per-thread table after the format table: thread, core, tasks, steps, elapsed, rate, last format, last value;
- `--json` appends a `threads` array (`thread/core/tasks/steps/elapsed_ms/rate/last_format/last_reason/last_value`); `pool_threads` and `process_sleep_ms` are always present;
- `-m all` only; passing it in single-format mode exits 2.

## Loop, timeout, warnings and rejected options

`-l N` repeats the whole task queue N times and accumulates steps; `-l -1` exits 2. `-t/--timeout` and `--max-seconds` apply per task walk. DPD/Dec128 emit red `[!!!]` on stderr; factor `< 1e-10` emits yellow; interactive tty confirmation waits up to 10 s (`y` to continue, `-y` skips, non-tty skips automatically); `-q` does not suppress stderr warnings.

Rejected in this mode: `--boost`, `--preset iron`, `--dump-events`, `-l -1` (process-wide `--priority` still works). `--dump <file>` writes only the empty schema v2 header with a note. All rejections happen before any thread starts: stderr, exit 2, empty stdout.

## Hard pinning

Pool thread k binds to logical core `(base + k) % logical_cores`, base 0 by default; `--pin <base>` only shifts the base (out of range exits 2). Windows uses `SetThreadAffinityMask`, Linux `pthread_setaffinity_np`; the live core column reports the observed CPU and appends `*` on mismatch.

## Output

Human table: one row per format, `total` row, footnote with wall clock, total steps, pool size, task count, `dynamic queue, no format barrier`, and pass count; `--thread-summary` appends the per-thread table.

Live block (tty stdout or `EAFRDT_LIVE=1`) redraws every `-r/--refresh` ms (default 1000; `-r 0` falls back to 1000), **one line per pool thread**:

```
-- pool of 8 workers · 3/104 tasks done · dynamic format queue, no format barrier
[              12] FP32        w1/8 c00 = 1.293606e0                 11.081 ms      1.1 K steps/s
[               0] --          w2/8 c01 = -                          0.000 ms          0 steps/s
```

Idle threads render `--`; height clipping ends with `… N more threads not shown`. Redirected stdout disables the live block and notes `live block off`. `EAFRDT_LIVE=1/0` overrides. `--json` is single-line with `system/pool_threads/process_sleep_ms/formats/workers`, plus `threads` when `--thread-summary` is on.

## Exit codes

| Code | Meaning |
|---|---|
| 0 | all tasks finished, table/JSON written |
| 1 | cancelled at confirmation gate or no worker thread started |
| 2 | invalid option combination or unknown format |