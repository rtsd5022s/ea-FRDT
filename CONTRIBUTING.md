# Contributing

## Building

### Prerequisites

- C23 compiler: GCC 13+ or Clang 16+. **MSVC is not supported** (CMake aborts on it, and
  the sources refuse the windows-msvc target).
- CMake 3.20+
- On Windows: `winmm` (linked automatically via CMake on WIN32)

### Build commands (CMake)

```bash
cmake -B build
cmake --build build -j
```

CMake defaults to `Release`, uses `CMAKE_C_STANDARD 23`, enables
`-Wall -Wextra -Wno-unused-parameter`, and names the executable `ea-FRDT`.

### Raw compiler (no CMake)

```bash
# Linux (needs the POSIX threads library and libm)
gcc -std=c23 -O2 -Wall -Wextra -pthread -Iinclude \
    src/main.c src/fw_num.c src/fw_str.c src/fw_globals.c src/fw_bin.c src/fw_dec.c \
    src/fw_dpd.c src/fw_fmt.c src/fw_walk.c src/fw_dump.c src/fw_cui.c src/fw_plat.c \
    -lm -o ea-FRDT

# Windows (MSYS2 clang64 — recommended release, LLVM native, thin LTO)
C:\msys64\clang64\bin\clang.exe -std=c23 -Oz -flto=thin \
    -ffunction-sections -fdata-sections -Wl,--gc-sections \
    -static \
    -Iinclude -I. src/*.c -lwinmm -o ea-FRDT

# ucrt64 GCC works too and is what CI's fourth cell uses:
C:\msys64\ucrt64\bin\gcc.exe -std=c23 -O3 -Wall -Wextra \
    -Iinclude -I. src/*.c -lwinmm -o ea-FRDT
```

`src/*.c` is `main.c` plus the twelve `fw_*.c` modules; there is no C++ file to link and no
C++ runtime to pull in. On Windows both MSYS2 environments need their own `bin` directory on
`PATH` at run time (for the MinGW runtime DLLs) when you do not pass `-static`.

## Code layout

- Public headers live in `include/`: `fw.h` (u128/u256 and the value union), `fw_fmt.h`
  (format registry, engines, walk entry points, `fw_progress`), `fw_str.h`, `fw_dump.h`,
  `fw_cui.h`, `fw_plat.h`. `src/fw_internal.h` is private to the tree.
- One module per concern in `src/`: `fw_num` (integer math), `fw_str`, `fw_globals`
  (options/results), `fw_bin` (FK_BIN / FK_X87 / FK_Q128), `fw_dec` (FK_DEC / FK_BIGDEC),
  `fw_dpd`, `fw_fmt` (registry + `switch` dispatch), `fw_walk` (the single stepping driver),
  `fw_dump`, `fw_cui` (all printing), `fw_plat` (Win32/POSIX), plus `main.c`.
- `fw_walk.c` is the only place that advances a value, and `fw_cui.c` is the only place that
  prints. A new engine or format must not write to stdout.
- User-visible bilingual strings go through `fw_tr(zh, en)` in `fw_globals.c`; add both
  strings together.
- Windows-specific code is wrapped in `#ifdef _WIN32`, Linux code in `#ifdef __linux__`.
- No third-party dependencies: no libquadmath, no `__float128`, no `__int128`, no Boost.

## Pull requests

1. Fork, branch from `main`.
2. Build with zero warnings under `-Wall -Wextra`; CI fails on any `warning:` line.
3. Run the gates locally:
   ```bash
   pwsh tests/run_tests.ps1                     # ends with ALL TESTS PASSED
   pwsh tests/run_format_matrix.ps1             # MATRIX TOTAL=17 PASS=17
   pwsh tests/verify_cli_contract.ps1 -Exe <abs path to ea-FRDT.exe> -TmpDir <abs temp dir>
   bash tests/ci_smoke.sh                       # needs CC / GEN / PY / MSYSTEM
   ```
   Smoke test a native and a hand-rolled format as well:
   ```bash
   ./ea-FRDT 0 -m f32 -t 5
   ./ea-FRDT 0 -m dec32 -g addulp
   ```
   Optionally validate a dump round trip: `./ea-FRDT 0 -m f64 --dump walk.bin` and inspect it
   with `python dump_inspect.py walk.bin`.
4. Update the paired CN/EN docs under `docs/` when a flag, default, exit reason, or format
   behavior changes; `tests/verify_cli_contract.ps1` is the executable version of that
   contract, so extend it with any new human-visible behavior.
5. Open a PR describing what changed and why.

## Reporting bugs

Use the bug report template. Include: compiler, OS, exact command line, expected vs actual
output, and the hex bit pattern or step count when relevant.
