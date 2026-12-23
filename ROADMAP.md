# Roadmap

This is a working roadmap, not a promise of dates. Priorities are kept deliberately narrow: correctness, reproducibility, and a low-friction first run matter more than feature count.

## Current baseline — v1.0.7

- Pure-integer C23 implementation with 17 binary and decimal formats (fp4/fp6/fp8/bf16/tf32/f16/f32/f64/fp128, x87 80-bit, BID dec32/64/128, DPD32/64/128).
- Single-format walker and dynamic worker-pool `-m all` mode with `-j ALL` default, core pinning, `--sleep`, `--thread-summary`, and bilingual `-h`.
- C ABI shared library (`libeafrdt`) with install/export/example tests.
- Four CI cells: Linux GCC, Linux Clang, Windows MSYS2 clang64, Windows MSYS2 ucrt64 GCC.

## Near term — release and contributor experience

In progress / queued:

- [x] Publish both Windows and Linux x86_64 static release binaries, with `.zip` packaging for Windows and a `SHA256SUMS` file.
- [x] Add real-command terminal snapshot (`assets/demo-terminal.svg`) to the README and keep the top-level demo text generated from an actual run.
- [x] Add issue-template configuration, `SUPPORT.md`, and Discussions guidance.
- [ ] Keep the four CI cells green and the release smoke test passing on every tag.
- [ ] Expand machine-readable verification notes when a release binary differs from a source build only by toolchain metadata.

## Under evaluation — not committed

These are candidates only; they start when someone has the hardware or time to verify them properly:

- CI coverage for ARM64 Linux or macOS (currently untested, no configured runner).
- A packaged Linux archive with an install script (the current release ships the static executable directly).
- Additional format presets or dump tooling, if a concrete verification use case is shown.

## Non-goals

- MSVC, clang-cl, or Visual Studio C++ builds.
- C++ runtime, libquadmath, external numeric libraries, GUI, GPU path, telemetry, or cloud service.
- A "GFLOPS score" benchmark; ea-FRDT is a boundary-walking and stress-testing tool, not a throughput scoreboard.
- Maintaining multiple language rewrites of the core.

## How to influence priorities

Open a [Discussion — Ideas](https://github.com/rtsd5022s/ea-FRDT/discussions/categories/ideas) with the use case, platform, and command output you expect. Reproducible test cases and small PRs move items faster than vote counts.