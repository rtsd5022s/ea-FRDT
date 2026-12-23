# ea-FRDT deterministic regression runner.
# Builds a throwaway binary under tests/tmp (git-ignored), regenerates raw samples,
# and runs the two strict verifiers. Exit code 0 only if both verifiers pass.
# Toolchain: GNU/Clang target only (MSVC is not supported by this project).

$ErrorActionPreference = 'Continue'
$root  = Split-Path -Parent $PSScriptRoot
$tests = $PSScriptRoot
$tmp   = Join-Path $tests 'tmp'
New-Item -ItemType Directory -Force $tmp | Out-Null

# MSYS2 clang64 / coreutils on PATH; adjust only if your install differs.
$env:PATH = "C:\msys64\clang64\bin;C:\msys64\usr\bin;" + $env:PATH

# Locate a real Python executable. A same-name Alias/Function shadows the actual exe in
# Get-Command and exposes an empty Source, so scan PATH entries directly (python then python3).
$py = $null
$pyNames = @('python.exe','python3.exe','python','python3')
foreach ($dir in ($env:PATH -split ';' | Where-Object { $_ } | Select-Object -Unique)) {
    foreach ($n in $pyNames) {
        $cand = Join-Path $dir $n
        if (Test-Path -LiteralPath $cand) { $py = $cand; break }
    }
    if ($py) { break }
}
if (-not $py) {
    foreach ($c in @('python','python3')) {
        foreach ($g in @(Get-Command $c -ErrorAction SilentlyContinue)) {
            if ($g.CommandType -eq 'Application' -and $g.Source) { $py = $g.Source; break }
        }
        if ($py) { break }
    }
}
if (-not $py) { Write-Host 'python/python3 executable not found on PATH'; exit 1 }

# 1) Build test executable into ignored tmp.
$exe = Join-Path $tmp 'frdt_test.exe'
& clang -std=c23 -O2 -Wall -Wextra -I (Join-Path $root 'include') `
    (Join-Path $root 'src/main.c') `
    (Join-Path $root 'src/fw_num.c') `
    (Join-Path $root 'src/fw_str.c') `
    (Join-Path $root 'src/fw_globals.c') `
    (Join-Path $root 'src/fw_bin.c') `
    (Join-Path $root 'src/fw_dec.c') `
    (Join-Path $root 'src/fw_dpd.c') `
    (Join-Path $root 'src/fw_fmt.c') `
    (Join-Path $root 'src/fw_walk.c') `
    (Join-Path $root 'src/fw_dump.c') `
    (Join-Path $root 'src/fw_cui.c') `
    (Join-Path $root 'src/fw_plat.c') `
    -lwinmm -o $exe
if ($LASTEXITCODE -ne 0) { Write-Host "BUILD FAILED ec=$LASTEXITCODE"; exit 1 }

# 2) Drop previous generated samples.
Get-ChildItem -LiteralPath $tmp -Filter *.bin -File | Remove-Item -Force

function Run($name, [string[]]$pa) {
    $out = Join-Path $tmp ($name + '.bin')
    if (Test-Path -LiteralPath $out) { Remove-Item -LiteralPath $out -Force }
    'y' | & $exe @pa 2>$null
    if ($LASTEXITCODE -ne 0) { Write-Host ("RUN_NONZERO {0} ec={1}" -f $name, $LASTEXITCODE) }
}

# 3) Endian / width pairs. Default = little-endian; big = --dump-endian big.
Run 'f32_le'       @('1','-t','1','-m','f32','--dump',(Join-Path $tmp 'f32_le.bin'),'--dump-raw')
Run 'f32_be'       @('1','-t','1','-m','f32','--dump',(Join-Path $tmp 'f32_be.bin'),'--dump-raw','--dump-endian','big')
Run 'f64_le'       @('1','-t','1','-m','f64','--dump',(Join-Path $tmp 'f64_le.bin'),'--dump-raw')
Run 'f64_be'       @('1','-t','1','-m','f64','--dump',(Join-Path $tmp 'f64_be.bin'),'--dump-raw','--dump-endian','big')
Run 'tf32_nat_le'  @('1','-t','1','-m','tf32','--dump',(Join-Path $tmp 'tf32_nat_le.bin'),'--dump-raw')
Run 'tf32_nat_be'  @('1','-t','1','-m','tf32','--dump',(Join-Path $tmp 'tf32_nat_be.bin'),'--dump-raw','--dump-endian','big')
Run 'bf16_nat_le'  @('1','-t','1','-m','bf16','--dump',(Join-Path $tmp 'bf16_nat_le.bin'),'--dump-raw')
Run 'bf16_nat_be'  @('1','-t','1','-m','bf16','--dump',(Join-Path $tmp 'bf16_nat_be.bin'),'--dump-raw','--dump-endian','big')
Run 't32pk_le'     @('1','-t','1','-m','tf32','--dump',(Join-Path $tmp 't32pk_le.bin'),'--dump-packed','--dump-raw')
Run 't32pk_be'     @('1','-t','1','-m','tf32','--dump',(Join-Path $tmp 't32pk_be.bin'),'--dump-packed','--dump-raw','--dump-endian','big')
Run 'fp8_le'       @('1','-t','1','-m','fp8','--dump',(Join-Path $tmp 'fp8_le.bin'),'--dump-raw')
Run 'fp8_be'       @('1','-t','1','-m','fp8','--dump',(Join-Path $tmp 'fp8_be.bin'),'--dump-raw','--dump-endian','big')
Run 'x87_le'       @('1','-t','1','-m','x87','--dump',(Join-Path $tmp 'x87_le.bin'),'--dump-raw')
Run 'x87_be'       @('1','-t','1','-m','x87','--dump',(Join-Path $tmp 'x87_be.bin'),'--dump-raw','--dump-endian','big')
Run 'fp128_le'     @('1','-t','1','-m','fp128','--dump',(Join-Path $tmp 'fp128_le.bin'),'--dump-raw')
Run 'fp128_be'     @('1','-t','1','-m','fp128','--dump',(Join-Path $tmp 'fp128_be.bin'),'--dump-raw','--dump-endian','big')
Run 'dec32_le'     @('1','-t','1','-m','dec32','--dump',(Join-Path $tmp 'dec32_le.bin'),'--dump-raw')
Run 'dec32_be'     @('1','-t','1','-m','dec32','--dump',(Join-Path $tmp 'dec32_be.bin'),'--dump-raw','--dump-endian','big')
Run 'dpd32_le'     @('1','-t','1','-m','dpd32','--dump',(Join-Path $tmp 'dpd32_le.bin'),'--dump-raw')
Run 'dpd32_be'     @('1','-t','1','-m','dpd32','--dump',(Join-Path $tmp 'dpd32_be.bin'),'--dump-raw','--dump-endian','big')
Run 'fp16_le'      @('1','-t','1','-m','fp16','--dump',(Join-Path $tmp 'fp16_le.bin'),'--dump-raw')
Run 'fp16_be'      @('1','-t','1','-m','fp16','--dump',(Join-Path $tmp 'fp16_be.bin'),'--dump-raw','--dump-endian','big')
Run 'dec64_le'     @('1','-t','1','-m','dec64','--dump',(Join-Path $tmp 'dec64_le.bin'),'--dump-raw')
Run 'dec64_be'     @('1','-t','1','-m','dec64','--dump',(Join-Path $tmp 'dec64_be.bin'),'--dump-raw','--dump-endian','big')
Run 'dec128_le'    @('1','-t','1','-m','dec128','--dump',(Join-Path $tmp 'dec128_le.bin'),'--dump-raw')
Run 'dec128_be'    @('1','-t','1','-m','dec128','--dump',(Join-Path $tmp 'dec128_be.bin'),'--dump-raw','--dump-endian','big')
Run 'dpd64_le'     @('1','-t','1','-m','dpd64','--dump',(Join-Path $tmp 'dpd64_le.bin'),'--dump-raw')
Run 'dpd64_be'     @('1','-t','1','-m','dpd64','--dump',(Join-Path $tmp 'dpd64_be.bin'),'--dump-raw','--dump-endian','big')
Run 'dpd128_le'    @('1','-t','1','-m','dpd128','--dump',(Join-Path $tmp 'dpd128_le.bin'),'--dump-raw')
Run 'dpd128_be'    @('1','-t','1','-m','dpd128','--dump',(Join-Path $tmp 'dpd128_be.bin'),'--dump-raw','--dump-endian','big')

# 4) Raw / header / -m all behaviour.
Run 'v2'           @('1','-t','1','-m','f32','--dump',(Join-Path $tmp 'v2.bin'))
Run 'raw_le'       @('1','-m','f32','--steps','512','--dump',(Join-Path $tmp 'raw_le.bin'),'--dump-raw')
Run 'raw_nh'       @('1','-m','f32','--steps','512','--dump',(Join-Path $tmp 'raw_nh.bin'),'--dump-no-header')
Run 'raw_tf32pack' @('1','-t','1','-m','tf32','--dump',(Join-Path $tmp 'raw_tf32pack.bin'),'--dump-packed','--dump-raw')
Run 'allraw'       @('1','-t','1','-q','-m','all','--dump',(Join-Path $tmp 'allraw.bin'),'--dump-raw')
Run 'all_v2'       @('1','-t','1','-q','-m','all','--dump',(Join-Path $tmp 'all_v2.bin'))

# 5) Strict verifiers.
& $py (Join-Path $tests 'verify_endian.py') $tmp
$e1 = $LASTEXITCODE
& $py (Join-Path $tests 'verify_raw.py') $tmp (Join-Path $root 'dump_inspect.py')
$e2 = $LASTEXITCODE

if ($e1 -ne 0 -or $e2 -ne 0) {
    Write-Host ("FAILED endian={0} raw={1}" -f $e1, $e2)
    exit 1
}

# 6) CLI behavioral contract: exit-code guards, pure JSON stream, warning routing,
#    underflow terminal value and the packed active header bit (0x0B).
& (Join-Path $tests 'verify_cli_contract.ps1') -Exe $exe -TmpDir $tmp
$e3 = $LASTEXITCODE
if ($e3 -ne 0) {
    Write-Host ("FAILED contract={0}" -f $e3)
    exit 1
}

# 6b) Full CLI parameter-matrix regression (formats, engines, display, controls,
#     dump modifiers, standalone modes, -m all scheduling/pinning/live output).
& (Join-Path $tests 'run_param_matrix.ps1') -Exe $exe -TmpDir (Join-Path $tmp 'param')
$e3b = $LASTEXITCODE
if ($e3b -ne 0) {
    Write-Host ("FAILED param-matrix={0}" -f $e3b)
    exit 1
}

# 7) Differential regression against the retired C++ reference binary (dist\ea-FRDT.exe):
#    17 formats' steps/reason/final_value must match, and every non-exempt dump payload
#    must be byte-identical. Skipped (with a notice) when the reference binary is absent.
& (Join-Path $tests 'verify_parity.ps1') -Exe $exe -TmpDir $tmp
$e4 = $LASTEXITCODE
if ($e4 -ne 0) {
    Write-Host ("FAILED parity={0}" -f $e4)
    exit 1
}

# 8) Library packaging: configure, build, install into a throwaway prefix, then build
#    examples/ against the installed package (find_package -> eafrdt::eafrdt) and run it.
#    This is what proves libeafrdt is consumable, not merely present.
$cmake = 'C:\msys64\ucrt64\bin\cmake.exe'
$ctest = Join-Path $tmp 'pkg'
$prefix = Join-Path $ctest 'prefix'
if (-not (Test-Path -LiteralPath $cmake)) {
    Write-Host 'SKIP library packaging: cmake not found'
} else {
    Get-ChildItem -LiteralPath $ctest -ErrorAction SilentlyContinue | Out-Null
    New-Item -ItemType Directory -Force $ctest | Out-Null
    $build = Join-Path $ctest 'build'
    $cfg = Join-Path $ctest 'consumer'
    & $cmake -S $root -B $build -G Ninja -DCMAKE_C_COMPILER=C:\msys64\clang64\bin\clang.exe `
             -DCMAKE_BUILD_TYPE=Release *> (Join-Path $ctest 'configure.log')
    $k1 = $LASTEXITCODE
    & $cmake --build $build *> (Join-Path $ctest 'build.log')
    $k2 = $LASTEXITCODE
    & $cmake --install $build --prefix $prefix *> (Join-Path $ctest 'install.log')
    $k3 = $LASTEXITCODE
    $hdr = Join-Path $prefix 'include\c_api.h'
    $pkgcfg = Join-Path $prefix 'lib\cmake\eafrdt\eafrdtConfig.cmake'
    $pchead = Join-Path $prefix 'lib\pkgconfig\eafrdt.pc'
    $lib = Join-Path $prefix 'bin\libeafrdt.dll'
    $okFiles = (Test-Path -LiteralPath $hdr) -and (Test-Path -LiteralPath $pkgcfg) -and
               (Test-Path -LiteralPath $pchead) -and (Test-Path -LiteralPath $lib)
    $failPkg = ($k1 -ne 0) -or ($k2 -ne 0) -or ($k3 -ne 0) -or (-not $okFiles)
    if ($failPkg) {
        Write-Host ("FAILED packaging configure={0} build={1} install={2} layout={3}" -f $k1, $k2, $k3, $okFiles)
        exit 1
    }

    $prefixFwd = $prefix -replace '\\', '/'
    & $cmake -S (Join-Path $root 'examples') -B $cfg -G Ninja `
             -DCMAKE_C_COMPILER=C:\msys64\clang64\bin\clang.exe `
             -DCMAKE_PREFIX_PATH="$prefixFwd" -DCMAKE_BUILD_TYPE=Release *> (Join-Path $ctest 'consumer-config.log')
    $k4 = $LASTEXITCODE
    & $cmake --build $cfg *> (Join-Path $ctest 'consumer-build.log')
    $k5 = $LASTEXITCODE
    if ($k4 -ne 0 -or $k5 -ne 0) {
        Write-Host ("FAILED external consumer configure={0} build={1}" -f $k4, $k5)
        exit 1
    }
    $env:PATH = (Join-Path $prefix 'bin') + ';' + $env:PATH
    $run = & (Join-Path $cfg 'eafrdt-consumer.exe') 2>&1
    $k6 = $LASTEXITCODE
    $sawVersion = ($run | Select-String -SimpleMatch 'libeafrdt 1.0.7, 17 formats').Count -eq 1
    $sawWalk = ($run | Select-String -SimpleMatch 'walk f16').Count -eq 1
    if ($k6 -ne 0 -or -not $sawVersion -or -not $sawWalk) {
        Write-Host ("FAILED external consumer run ec={0} version-banner={1} walk-line={2}" -f $k6, $sawVersion, $sawWalk)
        Write-Host ($run | Out-String)
        exit 1
    }
    Write-Host 'PASS library packaging: install layout + external consumer build/run'
}

Write-Host "ALL TESTS PASSED"
exit 0
