# The Birth of ea-FRDT

> **Status (Oct 2026):** this repository is a pure C23 implementation — twelve C translation units, no C++ source, no C++ runtime. The previous C++23 tree is archived under `backup/` and is not built. Build, layout and library usage are described in the root `README.md`, `CHANGELOG.md` and `libeafrdt/README.md`.


> Note: this narrative records design motivations and early-prototype decisions. Early rough step counts and old-machine timings are historical only; authoritative reference steps/timings for the current build live in BASELINE_EN.md, and implementation details follow the source code.

## 1. The Starting Point: A Boring Afternoon

In the autumn of 2026, on a perfectly ordinary afternoon, I was debugging a floating-point boundary issue. A number had suddenly turned into infinity at some strange point, and I was doing nothing more exotic than multiplying 1.0 by 1.02. I wrote a script, about twenty lines of Python, that started at 1.0, multiplied by 1.02 each step, and printed every result until overflow.

I ran it and watched the numbers grow: from 1 to 10, to 100, to 1e10, to 1e20, until near step 4481 I saw overflow. I stared at that number for a long time.

Then I thought: what if I used a different format? What about float16? What about bfloat16? What about that almost-forgotten 80-bit x87 extended precision?

That question was the seed of ea-FRDT.

The first version was ugly: one C file, a main function, a for loop, a printf; start at 1.0, multiply by 1.02 until overflow, print the count. About fifty lines. I ran it on float, double, and long double and watched how many steps each took.

I noticed a striking spread: step counts to overflow differ enormously across formats for the same ×1.02 factor (early prototype rough marks: float ≈ 4481, long double in the hundreds-of-thousands; current reference counts are in BASELINE_EN.md). The main reason was not higher precision but a larger exponent range. Float has 8 exponent bits (max ≈ 3.4e38), double 11 (≈1.8e308), x87 15 (≈1.2e4932); the exponent width sets the reachable ceiling and therefore how many multiplies reach it.

I wrote that magnitude down. It was the first baseline.

## 2. Expansion: From One Format to Seventeen

The initial script only tested float and double. But I was not satisfied for long.

I started adding formats. First float16—the 16-bit half-precision popular in GPUs and deep learning. Then bfloat16—the 16-bit format used in TPUs, with the same exponent width as float32 but fewer mantissa bits. Then tf32—the 19-bit format in NVIDIA A100.

Each format required bit-operation simulation. Float16 has 5 exponent bits and 10 mantissa bits; bfloat16 has 8 exponent bits and 7 mantissa bits. I could not rely solely on hardware float16 (not every CPU supports it), so I emulated it in integer registers: split sign, exponent, mantissa, and do shifts, masks, and adds in ordinary 64-bit registers.

That was the beginning of "hand-rolled bit-level emulation."

Then came fp8—E4M3 (4 exponent, 3 mantissa) and E5M2 (5 exponent, 2 mantissa). fp4 and fp6 were even more extreme—4-bit and 6-bit floats barely storing numbers outside near 0 and 1.

By this point I had nine binary formats: fp4, fp6, fp8-e4m3, fp8-e5m2, float16, bfloat16, tf32, float32, float64. The code had grown from fifty lines to five hundred.

But I was still not satisfied.

## 3. The Deep Hole: x87 and fp128

The 80-bit x87 extended precision is a strange artifact, not part of IEEE 754; Intel designed it in 1980 for the 8087 coprocessor. Eighty bits: 1 sign, 15 exponent, 64 mantissa.

On modern CPUs x87 is largely microcoded, and x86-64 compilers default to SSE2 rather than x87. I wanted to test x87 without depending on hardware x87, in case the tool ran where that FPU was unavailable.

So I emulated x87 in pure software: sign, 15-bit exponent, 64-bit mantissa handled with shifts, masks, and adds in 64-bit integer registers—not for speed, but for portability and determinism.

Then fp128—a 128-bit binary128 with 15 exponent bits and 112 mantissa bits, defined by IEEE 754-2008 but barely implemented in hardware; GCC's libquadmath provides `__float128`, a third-party dependency I chose not to add.

So I emulated fp128 in pure software too. 112 mantissa bits require a wider product than a single 64-bit register; multiple 64-bit words are assembled for schoolbook multiplication: multiply per word, add, propagate carry. It was among the hardest code I wrote.

x87 and fp128 both walk toward very large exponent ceilings, at the same order of magnitude; because their mantissa widths differ, their counts need not be equal. See BASELINE_EN.md for current reference values.

## 4. Decimal: BID and DPD

By now I had eleven binary formats, but floating point is not only binary.

IEEE 754-2008 added decimal floating point: decimal32/64/128, important in finance because humans use decimal and binary float cannot represent 0.1 or 0.2 exactly.

Two encodings exist: BID (Binary Integer Decimal) and DPD (Densely Packed Decimal). BID stores a binary-integer coefficient and multiplies in binary before adjusting the exponent by powers of 10. DPD stores a decimal digit string: three digits (000–999) pack into 10 bits (10^3=1000 < 1024=2^10), and multiplication proceeds per decimal digit with carry propagation.

I did BID first. dec32's coefficient was narrow and simple; dec64 manageable; dec128 has 34 decimal digits and needs a very wide binary integer that no single 64-bit register holds.

That is why a 256-bit type was built: a pure-software unsigned big integer in four 64-bit words using schoolbook multiplication. Today it is `fw_u256` in `src/fw_num.c`, and it deliberately does not use `__int128` (see UINT256_EN.md).

It took a long time: multiply, divide-by-10, compare, read-low-word, each with careful carry handling. Dec128's reference count is on the order of 700k steps (current value in BASELINE_EN.md).

Then DPD. The single-declet codec is a lookup table; simpler than big-integer BID, but per-digit decimal multiplication lacks a hardware multiplier and must add/carry digit by digit. DPD and BID agree numerically; only the bit encoding differs. The multi-declet concatenation pack/unpack subunit was later added; its round-trip check now lives in `ea-FRDT 0 --self-test`.

At this point I had 17 formats: 11 binary + 6 decimal (3 BID + 3 DPD). Note that the default `-m all` chain runs 13 of 17; DPD×3 and Dec128 are excluded by default and added via `--only`.

## 5. Concurrency: Multi-Threaded Stress Testing

A single format was slow; old machines showed Dec128 at ten-second scale and x87 at a few seconds, but timing varies strongly with machine, optimization level, and build (see BASELINE_EN.md). Running everything single-threaded would take a long time.

So I added multi-threading. The first version spawned N workers, each running the whole chain, with no shared state. The C23 rewrite went the other way: `-m all` now starts **one single-threaded worker per (format, replica) pair** (times `-j`), because the per-format walk is the unit of work and the chain no longer needs to be duplicated per worker.

Key decisions:

**Core pinning.** The C++ version pinned each worker to a 0-based logical core (`SetThreadAffinityMask` + `THREAD_PRIORITY_TIME_CRITICAL` on Windows; `pthread_setaffinity_np` + best-effort `SCHED_BATCH`/`nice(-5)` on Linux). The C23 CLI kept the primitives (`fw_set_thread_affinity`, `fw_boost_thread_priority`) and exposes them as `--pin` / `--boost` / `--preset iron`. `--pin` binds the single-format thread; `-m all` has swung back to **hard pinning by default** (it had briefly been unpinned by default) — worker k of each format is bound to `(base+k) % logical_cores`, base 0 unless `--pin <base>` shifts it, because an unpinned thread migrates across cores and makes the live core column and step rate jump every second. `--boost` stays single-format only: N workers all at real-time priority would starve the machine's UI threads.

**Cache-line isolation.** The C++ version padded every worker state to 64 bytes (`alignas(64)`) to avoid false sharing. The C23 rewrite removed the need entirely: each worker owns a private `worker_arg` that only it writes, and no counter is shared, so there is nothing to pad.

**Enum switch dispatch.** I first stored step functions in `std::function` and called them indirectly; type erasure and indirect calls resist inlining. This was rewritten as `enum FmtId` plus a direct switch, letting the compiler inline each step function into its case — and in C23 it survived as plain `switch (f->kind)` with no function pointers at all.

## 6. Polish: The Small Traps

**Step-count consistency.** A wrong rounding direction when a value sits exactly between two representable points drifts the count; fixing the boundary keeps the count deterministic for the same factor and implementation. Current reference values are in BASELINE_EN.md.

**Bilingual UI.** Every user-visible string goes through the `fw_tr(zh, en)` table (Chinese and English). This mattered because international users would not read Chinese; the default UI language is `zh`, switched to English with `--lang en`.

**Ctrl+C.** The C++ version set a stop flag so workers exited gracefully. The C23 build installs a SIGINT handler that restores the console (timer resolution, terminal state) and exits with code 130 immediately; a partially finished chain prints no summary table. That is deliberate: a stress run interrupted by hand has no meaningful totals.

**Slow-format confirmation gate.** DPD is pure per-digit decimal arithmetic and Dec128 uses the big-integer multiply; both are slow. The gate appears only in `-m all`, and only on an interactive terminal: a chain containing DPD32/64/128 or Dec128 raises a level-2 red `[!!!]`, a factor below `1e-10` raises a level-1 yellow `[!]`. Press `y` within 10 s to continue; otherwise it prints `cancelled` and exits 1. `-y`, `-q`, or a piped stdin skip the gate, so scripts cannot hang. Single-format mode prints the same warnings straight to stderr without asking.

**Input safety.** Echoes strip ESC, C0 controls, and DEL; `0x` Raw input is validated, and malformed or out-of-range input exits with code 2, preventing terminal corruption by escape sequences.

## 7. The Compiler Story: GNU vs Clang

The project supports GNU/Clang toolchains and explicitly excludes MSVC. Early on, during the C++ era, g++ hit an internal compiler error on a template instantiation on this machine; switching to Clang avoided it. With no templates left, the C build compiles clean under both GCC and Clang, and `CMakeLists.txt` refuses MSVC at configure time.

Under MSYS2, clang64 is native LLVM with its own lld and thin-LTO support; `-Oz -flto=thin` together with section separation and `--gc-sections` shrinks the binary. Instruction-set choices such as `-march=native` (whether `mulx`/ADX emit depends on the microarchitecture) are build-level trade-offs and do not change numeric results.

## 8. Open-Source Preparation

After covering many formats with threading, bilingual output, input hardening, and a baseline, I prepared release materials: issue templates; CI (three jobs: Ubuntu GCC, Ubuntu Clang, and Windows MSYS2 clang64, each with a smoke test); README platform/compiler notes; a self-disclosing Limitations section; a disclaimer; the MIT license (LICENSE at the repo root); and SECURITY.md, CHANGELOG.md, and CONTRIBUTING.md.

## 9. What This Project Is

ea-FRDT is not a benchmark. It reports no GFLOPS and competes with neither SPEC CPU nor MLPerf.

It is a walking tool: start from a value, take fixed steps one at a time until the format cannot represent the number, printing the step count, an optional hex/bit pattern (`--bits`, off by default), and timing.

Its value is in verifying that an optimization pass did not break precision, inspecting CPU floating-point behavior, and auditing a financial decimal pipeline: compare reference step counts for a fixed ×1.02 factor (e.g. FP32 ≈ 4481, Dec128 on the order of 700k; see BASELINE_EN.md).

For the same factor, implementation, and rounding rule the count is deterministic and machine-independent—the CPU sets speed, not the numeric result—but counts can differ across compilers, optimization levels, or step modes; treat BASELINE_EN.md as the current reference and do not treat one machine's timing or count as a cross-build promise.

## 10. Epilogue

It began on a boring afternoon with a twenty-line Python script and the question "what if I switch to float16?" and grew into a 17-format tool: first C++23, then rewritten as a pure C23 program (no C++ translation unit, no C++ runtime) with multi-threaded stress mode, bilingual output and a hand-rolled wide-integer layer.

It is not perfect. `fw_u256` uses n=4-word schoolbook multiplication, which beats Karatsuba at this size; revisit that at wider widths. Nothing in the tree uses `__int128`: the x87 64×64 product goes through `fw_u128_mul64` and the fp128 112×112 product through `fw_u256_mul`. The DPD declet round-trip is covered by `--self-test`. There is no GPU offload and no WebAssembly target.

But it is correct: every step is deterministic, bit patterns are auditable, and exit reasons are explainable (`overflow`, `underflow`, `identity->stop`, `safety->limit`, `timeout`, `nan`, `fixed`, plus `cancelled` at the gate).

That is ea-FRDT: silicon-level devil-grade hardware stress testing.
