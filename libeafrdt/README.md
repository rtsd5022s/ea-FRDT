# libeafrdt

ea-FRDT core algorithm as a standalone shared library (`libeafrdt.dll`) with a C ABI. Everything here is C23 — there is no C++ translation unit, no module interface, and no C++ runtime dependency.

## Relationship to the main CLI

- This directory is a **separate, optional** artifact. The CLI executable `ea-FRDT` (`src/main.c` + `include/fw*.h`) does **not** link this library.
- The DLL links the **same** core translation units as the CLI (`src/fw_num.c` … `src/fw_plat.c`, see `EAFRDT_CORE_SOURCES` in the root `CMakeLists.txt`) plus `libeafrdt/c_api.c`. One engine implementation, two entry surfaces — the C ABI and the CLI can never drift apart numerically.
- The root `CMakeLists.txt` builds the CLI and, with `EAFRDT_BUILD_SHARED=ON` (default), also builds `libeafrdt.dll`, `eafrdt-cli`, and `test_capi`. The full `ea-FRDT` CLI still does not link this library.
- The library contains no argv parsing, no ANSI terminal output and no interactive input; platform code (affinity, timer) comes from the shared `src/fw_plat.c`.

## Files

| File | Purpose |
|---|---|
| `c_api.h` | Public C ABI (format ids, reasons, version macros, lookup helpers); DLL consumers define `EAFRDT_USE_DLL` |
| `c_api.c` | ABI dispatch onto the shared format registry; serialises concurrent `eafrdt_walk` callers |
| `cli_main.c` | Minimal DLL-linked host (`eafrdt-cli`): format/start/multiplier/timeout |
| `test_capi.c` | C ABI acceptance check: all 17 formats' step counts and reasons |
| `../examples/consumer.c` | External-consumer example (`eafrdt-consumer`), also buildable standalone |
| `libeafrdt.dll` / `eafrdt-cli.exe` / `test_capi.exe` | CMake build outputs (git-ignored, not committed) |

## Build

The shared build is the normal path. From the repository root:

```bash
cmake -B build -G Ninja -DCMAKE_C_COMPILER=clang -DCMAKE_BUILD_TYPE=Release
cmake --build build
# build/libeafrdt.dll, build/liblibeafrdt.dll.a
# build/eafrdt-cli.exe, build/test_capi.exe, build/eafrdt-consumer.exe
```

`eafrdt-cli.exe`, `test_capi.exe` and `eafrdt-consumer.exe` must stay next to `libeafrdt.dll`. Windows consumers include `c_api.h` with `EAFRDT_USE_DLL` defined; the DLL itself is compiled with `EAFRDT_BUILD_DLL`.

## Install and consume

```bash
cmake --install build --prefix /path/to/prefix
```

| Installed path | Content |
|---|---|
| `include/c_api.h` | the only public header |
| `bin/libeafrdt.dll` | runtime library |
| `lib/liblibeafrdt.dll.a` | import library |
| `lib/cmake/eafrdt/eafrdtConfig.cmake` | `find_package(eafrdt 1.0 REQUIRED)` → `eafrdt::eafrdt` |
| `lib/pkgconfig/eafrdt.pc` | `pkg-config --cflags --libs eafrdt` |
| `bin/{ea-FRDT,eafrdt-cli,eafrdt-consumer}.exe` | CLI, minimal host, example |

```cmake
find_package(eafrdt 1.0 REQUIRED)      # brings the include dir, EAFRDT_USE_DLL, Threads, winmm
target_link_libraries(my_tool PRIVATE eafrdt::eafrdt)
```

```bash
clang -std=c23 -DEAFRDT_USE_DLL -I<prefix>/include my_tool.c \
      -L<prefix>/lib -llibeafrdt -o my_tool.exe    # add <prefix>/bin to PATH
```

`tests/run_tests.ps1` step 8 performs exactly this round-trip (configure → build → install → standalone `find_package` consumer → run), so the packaging path is under regression, not just documented.

## C usage

```c
#include "c_api.h"

int reason;
long long steps = eafrdt_walk(EAFRDT_F32, 1.0, 1.02, 0, &reason);
/* steps=4481, reason=EAFRDT_OVERFLOW */

const char *tok = eafrdt_format_token(EAFRDT_Q128);      /* "fp128" */
int id          = eafrdt_format_by_token("decimal128");  /* 13 (EAFRDT_BID128) */
int width       = eafrdt_format_bytes(EAFRDT_BID32);     /* 4 */
```

| Function | Contract |
|---|---|
| `long long eafrdt_walk(fmt, start, multiplier, timeout_sec, *reason)` | Walk until exit; returns steps, writes exit reason (may be NULL). `timeout_sec <= 0` = unlimited. 0 steps for an invalid `fmt`. |
| `const char *eafrdt_version(void)` | `EAFRDT_VERSION_STRING`, e.g. `"1.0.6"` |
| `int eafrdt_format_count(void)` | 17 (`EAFRDT_FMT_COUNT`) |
| `const char *eafrdt_format_token(fmt)` / `..._name(fmt)` | Static strings (`"fp128"` / `"FP128"`), NULL if invalid |
| `int eafrdt_format_bytes(fmt)` | Natural record width 1/2/4/8/16, 0 if invalid |
| `int eafrdt_format_by_token(token)` | Token or alias → id, `-1` if unknown |

Version macros in `c_api.h`: `EAFRDT_VERSION_MAJOR`, `EAFRDT_VERSION_MINOR`, `EAFRDT_VERSION_PATCH`, `EAFRDT_VERSION_STRING`.

Threading: the walk engine reports through process-wide state, so `eafrdt_walk` serialises callers internally (Win32 critical section). It is safe to call from any thread, but two walks never run in parallel inside one process. The lookup functions are pure and fully reentrant.

A static archive is still possible by hand — compile the core sources with `clang.exe -std=c23` (or `gcc -std=c23`), add `c_api.c`, and archive with `llvm-ar`/`ar`:

```bash
# Windows (MSYS2 clang64)
C:\msys64\clang64\bin\clang.exe -std=c23 -O2 -Iinclude -Ilibeafrdt -c ../src/fw_num.c -o fw_num.o
C:\msys64\clang64\bin\clang.exe -std=c23 -O2 -Iinclude -Ilibeafrdt -c c_api.c -o c_api.o
C:\msys64\clang64\bin\llvm-ar.exe rcs libeafrdt.a *.o

# Linux
cc -std=c23 -O2 -Iinclude -Ilibeafrdt -c c_api.c ../src/fw_*.c
ar rcs libeafrdt.a *.o
```

Link the acceptance program against the archive with a C compiler:

```bash
C:\msys64\clang64\bin\clang.exe -std=c23 -O2 -Ilibeafrdt test_capi.c libeafrdt.a -o test_capi.exe -lwinmm
cc -std=c23 -O2 -Ilibeafrdt test_capi.c libeafrdt.a -o test_capi -lpthread -lm
```

## Status and known limitations

Implemented:

- One engine, one loop: `fw_walk_format` drives every format with the same terminal ordering (overflow → underflow → NaN → 16-step identity → timeout → fixed steps).
- All 17 formats callable through the ABI; the DLL and the CLI produce identical step counts because they compile the same objects.
- No `long double`, no libquadmath, no `unsigned __int128` dependency in the decimal paths; u128/u256 are hand-rolled in `src/fw_num.c`.

Status measured with `start=1.0`, `factor=1.02`, default X102 multiply walk, `timeout=0` — this is exactly what `test_capi` asserts, and all 17 rows pass:

| Format | Steps | Reason |
|---|---:|---|
| fp4 / fp6 / fp8-e4m3 / fp8-e5m2 | 16 | identity (3) — multiplier rounds back to the same value |
| f16 | 574 | overflow (0) |
| bf16 | 3,913 | overflow (0) |
| tf32 | 4,623 | overflow (0) |
| f32 | 4,481 | overflow (0) |
| f64 | 35,843 | overflow (0) |
| x87 | 573,521 | overflow (0) |
| fp128 (q128) | 573,521 | overflow (0) |
| dec32 / dpd32 | 11,279 | overflow (0) |
| dec64 / dpd64 | 44,767 | overflow (0) |
| dec128 (BID) | 714,521 | overflow (0) |
| dpd128 | 714,521 | overflow (0) |

C ABI reasons (append-only, existing values unchanged):

| Value | Name | Meaning |
|---:|---|---|
| 0 | `EAFRDT_OVERFLOW` | inf reached |
| 1 | `EAFRDT_UNDERFLOW` | value flushed to zero |
| 2 | `EAFRDT_TIMEOUT` | `timeout_sec` elapsed |
| 3 | `EAFRDT_IDENTITY` | 16 consecutive steps left the value unchanged |
| 4 | `EAFRDT_NOT_A_NUMBER` | NaN reached |

Platform:

- No MSVC and no windows-msvc clang: `c_api.h` refuses them at preprocessing time. Use MSYS2 clang64 (MinGW target) or GCC/Clang on Linux.
- The C ABI is plain C — no STL, no runtime version coupling. The old libc++/libstdc++ mismatch (`undefined reference to std::__1::chrono…`) is gone with the C++ code.
- `test_capi.exe` is the acceptance check: it asserts all 17 step counts and reasons and exits non-zero on any mismatch.
- Packaging is verified, not assumed: `tests/run_tests.ps1` step 8 installs into a throwaway prefix, builds `examples/` against it with `find_package(eafrdt)` and runs the result.
- Not provided: a C++ wrapper, a Rust crate, static-library install rules, or a per-walk context object (walks serialise internally instead).
