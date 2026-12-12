#!/usr/bin/env bash
# Cross-platform CI smoke test for ea-FRDT (C23, GNU/Clang only).
#
# One script, four toolchain cells: Linux gcc, Linux clang, MSYS2 clang64,
# MSYS2 ucrt64 (GCC). It does what a release gate actually needs:
#   1. configure + build in Release, fail on any compiler warning,
#   2. --self-test (the 1017-check integer self test),
#   3. one smoke run per engine class (bit-level, binary, x87, BID, DPD),
#   4. v2 dump + dump_inspect.py CRC/geometry + the two exact-model oracles,
#   5. install the library, build the external consumer against the prefix,
#      run it, and run the C ABI test.
#
# Environment: CC (compiler command, default cc), GEN (cmake generator, optional),
# PY (python command, default python3).
set -euo pipefail

CC="${CC:-cc}"
GEN="${GEN:-}"
PY="${PY:-python3}"

# MSYS2: /usr/bin holds MSYS-native tools that link against msys-2.0.dll and read
# "D:/x" as a relative path. The matrix wants /clang64/bin or /ucrt64/bin, so put
# that first instead of trusting the inherited PATH order.
if [ -n "${MSYSTEM:-}" ]; then
    msys_prefix="/$(printf '%s' "$MSYSTEM" | tr '[:upper:]' '[:lower:]')"
    if [ -d "$msys_prefix/bin" ]; then
        PATH="$msys_prefix/bin:$PATH"
        export PATH
    fi
fi

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
BUILD="$ROOT/build-ci"
BUILD_EX="$ROOT/build-ci-examples"
PREFIX="$ROOT/build-ci-prefix"
TMP="$ROOT/build-ci-tmp"

EXE=""
case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*) EXE=".exe" ;;
esac

fail() { echo "::error::$*"; echo "FAILED: $*"; exit 1; }
note() { echo "== $*"; }

rm -rf "$BUILD" "$BUILD_EX" "$PREFIX" "$TMP"
mkdir -p "$TMP"

GENARG=()
[ -n "$GEN" ] && GENARG=(-G "$GEN")

# MSYS-native cmake (/usr/bin/cmake, linked against msys-2.0.dll) describes paths
# as POSIX and turns "D:/x" into a path relative to the current directory. A
# native cmake needs "D:/x". Standalone arguments get converted by MSYS on the
# way in, but values inside "-DNAME=value" do not, so map them here.
CMAKE_NATIVE=1
case "$(command -v cmake)" in
    /usr/*|/bin/*) CMAKE_NATIVE=0 ;;
esac
arg_path() {
    if [ "$CMAKE_NATIVE" = 1 ] && command -v cygpath >/dev/null 2>&1; then
        cygpath -m "$1"
    else
        printf '%s' "$1"
    fi
}
CC_ARG="$CC"
case "$CC" in
    /*) CC_ARG="$(arg_path "$CC")" ;;
esac

note "toolchain"
"$CC" --version | head -1
cmake --version | head -1
"$PY" --version
echo "  cc:    $(command -v "$CC")"
echo "  cmake: $(command -v cmake)"
echo "  paths: $([ "$CMAKE_NATIVE" = 1 ] && echo 'Windows form (native cmake)' || echo 'POSIX form (MSYS cmake)')"

note "configure"
if ! cmake -S "$ROOT" -B "$BUILD" "${GENARG[@]}" \
        -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$CC_ARG" >"$TMP/configure.log" 2>&1; then
    tail -60 "$TMP/configure.log"
    fail "cmake configure"
fi

note "build"
if ! cmake --build "$BUILD" -j 4 >"$TMP/build.log" 2>&1; then
    tail -80 "$TMP/build.log"
    fail "cmake build"
fi
if grep -q "warning:" "$TMP/build.log"; then
    grep "warning:" "$TMP/build.log"
    fail "compiler warnings are not allowed"
fi
echo "clean build, no warnings"

BIN="$BUILD/ea-FRDT$EXE"
[ -x "$BIN" ] || [ -f "$BIN" ] || fail "missing $BIN"

note "self-test"
"$BIN" --self-test >"$TMP/self.log" 2>&1 || { cat "$TMP/self.log"; fail "--self-test exit code"; }
grep -q "FAILS=0" "$TMP/self.log" || { cat "$TMP/self.log"; fail "--self-test reported failures"; }
tail -1 "$TMP/self.log"

note "per-engine smoke"
# fp4 = bit-level, f16 = FK_BIN, x87 = extended, dec32 = BID, dpd128 = DPD.
for fmt in fp4 f16 x87 dec32 dpd128; do
    "$BIN" 0 -m "$fmt" -t 30 -q --json >"$TMP/smoke_$fmt.json" 2>"$TMP/smoke_$fmt.err" || {
        cat "$TMP/smoke_$fmt.err"
        fail "smoke run $fmt"
    }
    "$PY" - "$TMP/smoke_$fmt.json" "$fmt" <<'PY' || fail "smoke JSON $fmt"
import json, sys
path, fmt = sys.argv[1], sys.argv[2]
d = json.load(open(path, encoding="utf-8"))
assert d["format"] == fmt, (d["format"], fmt)
assert int(d["steps"]) > 0, d["steps"]
assert d["reason"] in ("overflow", "underflow", "identity", "fixed"), d["reason"]
assert d["system"]["c_std"] == "c23", d["system"]
assert "cpp_std" not in d["system"], d["system"]
PY
    echo "  $fmt ok"
done

note "dump v2: inspector + exact-model oracles"
for fmt in f32 fp128 dec128; do
    "$BIN" 0 -m "$fmt" --steps 200 -q --dump "$TMP/pay_$fmt.bin" >/dev/null 2>&1 \
        || fail "dump $fmt"
    "$PY" "$ROOT/dump_inspect.py" "$TMP/pay_$fmt.bin" >"$TMP/inspect_$fmt.log" 2>&1 \
        || { tail -20 "$TMP/inspect_$fmt.log"; fail "dump_inspect $fmt"; }
    echo "  $fmt header/payload CRC ok"
done
"$PY" "$ROOT/tests/oracle_fp128.py"  "$TMP/pay_fp128.bin"  >"$TMP/oracle_fp128.log"  2>&1 \
    || { tail -20 "$TMP/oracle_fp128.log"; fail "fp128 exact-model oracle"; }
"$PY" "$ROOT/tests/oracle_dec128.py" "$TMP/pay_dec128.bin" >"$TMP/oracle_dec128.log" 2>&1 \
    || { tail -20 "$TMP/oracle_dec128.log"; fail "dec128 exact-model oracle"; }
echo "  fp128/dec128 match the exact-model oracles"

note "install + external consumer + C ABI"
cmake --install "$BUILD" --prefix "$PREFIX" >"$TMP/install.log" 2>&1 \
    || { tail -40 "$TMP/install.log"; fail "cmake --install"; }
[ -f "$PREFIX/include/c_api.h" ] || fail "installed header missing"
if command -v pkg-config >/dev/null 2>&1; then
    PCVER=$(PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" pkg-config --modversion eafrdt) \
        || fail "pkg-config cannot resolve eafrdt.pc"
    PCLIBS=$(PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" pkg-config --libs eafrdt) \
        || fail "pkg-config --libs eafrdt"
    [ "$PCVER" = "1.0.6" ] || fail "pkg-config version $PCVER != 1.0.6"
    PCLIBDIR=$(PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig" pkg-config --variable=libdir eafrdt)
    case "$PCLIBDIR" in
        *build-ci-prefix/*) ;;
        *) fail "pkg-config libdir '$PCLIBDIR' does not point into the install prefix (not relocatable)" ;;
    esac
    echo "  pkg-config: $PCVER ($PCLIBS)"
else
    echo "  (pkg-config not installed; .pc check skipped)"
fi
# MSYS rewrites argv values that look like paths before exec, so a drive-letter
# prefix handed to cmake.exe as "-DCMAKE_PREFIX_PATH=D:/a/x" arrives as
# "/d/a/x/D:/a/x". Put it in an initial-cache file instead: file contents are
# never rewritten, and -C's own argument is ordinary POSIX.
# Prefix form depends on which cmake runs. MSYS-native cmake (/usr/bin/cmake,
# linked against msys-2.0.dll) reads POSIX paths natively and turns "D:/x" into
# a path relative to the current directory. A native cmake needs "D:/x".
PREFIX_NATIVE="$(arg_path "$PREFIX")"
printf 'set(CMAKE_PREFIX_PATH "%s" CACHE PATH "install prefix under test")\n' "$PREFIX_NATIVE" >"$TMP/prefix-cache.cmake"
cmake -S "$ROOT/examples" -B "$BUILD_EX" -C "$TMP/prefix-cache.cmake" "${GENARG[@]}" \
      -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER="$CC_ARG" >"$TMP/examples.log" 2>&1 \
    || { tail -40 "$TMP/examples.log"; fail "external consumer configure"; }
cmake --build "$BUILD_EX" -j 4 >>"$TMP/examples.log" 2>&1 \
    || { tail -40 "$TMP/examples.log"; fail "external consumer build"; }
CONSUMER="$BUILD_EX/eafrdt-consumer$EXE"
[ -f "$CONSUMER" ] || fail "consumer binary missing"

case "$(uname -s)" in
    MINGW*|MSYS*|CYGWIN*)
        PATH="$PREFIX/bin:$PATH" "$CONSUMER" >"$TMP/consumer.log" 2>&1 \
            || { cat "$TMP/consumer.log"; fail "consumer run"; } ;;
    *)
        LD_LIBRARY_PATH="$PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$CONSUMER" >"$TMP/consumer.log" 2>&1 \
            || { cat "$TMP/consumer.log"; fail "consumer run"; } ;;
esac
grep -q "libeafrdt" "$TMP/consumer.log" || { cat "$TMP/consumer.log"; fail "consumer did not link the shared library"; }
echo "  consumer linked and ran against the installed prefix"

CAPI="$BUILD/test_capi$EXE"
if [ -f "$CAPI" ]; then
    case "$(uname -s)" in
        MINGW*|MSYS*|CYGWIN*) PATH="$PREFIX/bin:$PATH" "$CAPI" >"$TMP/capi.log" 2>&1 ;;
        *) LD_LIBRARY_PATH="$PREFIX/lib${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}" "$CAPI" >"$TMP/capi.log" 2>&1 ;;
    esac || { tail -30 "$TMP/capi.log"; fail "test_capi exit code"; }
    grep -q "FAILS=0" "$TMP/capi.log" || { tail -30 "$TMP/capi.log"; fail "test_capi reported failures"; }
    echo "  C ABI test ok"
else
    echo "  (test_capi not built in this configuration; skipped)"
fi

note "binary size"
SIZE=$(wc -c <"$BIN" | tr -d ' ')
echo "  ea-FRDT$EXE = $SIZE bytes ($((SIZE / 1024)) KiB)"
if [ "$SIZE" -gt 1048576 ]; then
    fail "binary grew past the 1 MiB red line ($SIZE bytes); a dependency probably crept in"
fi

echo "CI SMOKE PASSED ($CC)"
