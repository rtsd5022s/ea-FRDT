# Support

Thanks for trying **ea-FRDT**. This page lists the fastest ways to get help and report a problem.

## Before opening an issue

1. Run the built-in self-test and keep its output:

   ```bash
   ./ea-FRDT --self-test
   ```

2. Check the exact command-line behavior with:

   ```bash
   ./ea-FRDT --lang en -h
   ```

3. Search [existing issues](https://github.com/rtsd5022s/ea-FRDT/issues) and [Discussions](https://github.com/rtsd5022s/ea-FRDT/discussions).
4. Include in every report:
   - OS and architecture (for example Windows 11 x86_64, Ubuntu 24.04 x86_64)
   - CPU model
   - compiler and version (`clang --version` or `gcc --version`)
   - ea-FRDT version or commit hash (`./ea-FRDT --version`)
   - the exact command line and the relevant output (use `--json` when reporting numeric results)

## Where to ask

| Topic | Where |
|---|---|
| Usage questions, build help, comparing results | [Discussions — Q&A](https://github.com/rtsd5022s/ea-FRDT/discussions/categories/q-a) |
| General feedback or show your setup | [Discussions — General](https://github.com/rtsd5022s/ea-FRDT/discussions/categories/general) |
| Feature ideas and proposals | [Discussions — Ideas](https://github.com/rtsd5022s/ea-FRDT/discussions/categories/ideas) or a feature request issue |
| Reproducible crash, wrong output, or step-count drift | [Bug report issue](https://github.com/rtsd5022s/ea-FRDT/issues/new/choose) |
| Security vulnerability | Follow [SECURITY.md](SECURITY.md); do not open a public issue |
| Where the project is going | [ROADMAP.md](ROADMAP.md) |

## What this project does not support

- **MSVC / clang-cl / Visual Studio C++ toolchain** — intentionally rejected; use GCC or Clang with GNU-compatible targets.
- **C++ callers expecting a C++ API** — the core is C23 and exposes a C ABI library (`libeafrdt`) and CLI.
- **Guaranteed results on untested platforms** — macOS, BSD, ARM Linux, and RISC-V are not in CI yet.

Please keep reports technical and reproducible. A minimal command and its output are worth more than a long description.