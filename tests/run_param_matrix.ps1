# Full CLI parameter-matrix regression (Windows local).
# Sweeps formats, engines, step modes, display options, controls, dump modifiers,
# pairwise/probe/self-test paths and -m all scheduling/pinning/live output.
# Every valid case asserts exit 0 plus a JSON/output invariant; every invalid case
# asserts exit 2 and empty stdout. Exit 0 only when PARAM_FAILS=0.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$TmpDir
)

$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force $TmpDir | Out-Null
$script:Exe = (Resolve-Path -LiteralPath $Exe).Path
$script:so = Join-Path $TmpDir 'p.out'
$script:se = Join-Path $TmpDir 'p.err'
$script:checks = 0
$script:fails = New-Object System.Collections.Generic.List[string]
$script:groupStart = 0
$script:failStart = 0
$script:hw = [Environment]::ProcessorCount

function Invoke-Cli([string[]]$pa) {
    & $script:Exe @pa 1>$script:so 2>$script:se
    return $LASTEXITCODE
}
function Check($cond, [string]$msg) {
    $script:checks++
    if (-not [bool]$cond) {
        $script:fails.Add($msg)
        Write-Host ("FAIL {0}" -f $msg)
    }
}
function Begin-Group([string]$name) {
    $script:groupName = $name
    $script:groupStart = $script:checks
    $script:failStart = $script:fails.Count
}
function End-Group {
    Write-Host ("[{0}] {1} checks, {2} fails" -f $script:groupName,
        ($script:checks - $script:groupStart), ($script:fails.Count - $script:failStart))
}
function Read-Json([string]$file) {
    try {
        $t = Get-Content -LiteralPath $file -Raw
        if (-not $t) { return $null }
        return ($t | ConvertFrom-Json -ErrorAction Stop)
    } catch { return $null }
}
function Expect-Exit2([string]$label, [string[]]$pa) {
    $ec = Invoke-Cli $pa
    $outLen = if (Test-Path -LiteralPath $script:so) { (Get-Item -LiteralPath $script:so).Length } else { 0 }
    Check ($ec -eq 2 -and $outLen -eq 0) "$label exits 2 with empty stdout (ec=$ec bytes=$outLen)"
}

# ---------------------------------------------------------------- 1. formats
Begin-Group 'formats'
$canon = @('fp4','fp6','fp8','fp8-e5m2','bf16','tf32','f16','f32','f64','x87','fp128','dec32','dec64','dec128','dpd32','dpd64','dpd128')
foreach ($tok in $canon) {
    $ec = Invoke-Cli @('0','-m',$tok,'--steps','3','-q','--json')
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and $j.format -and $j.steps -eq 3 -and $j.reason -eq 'fixed') "single $tok steps=3 fixed (ec=$ec)"
}
$aliases = @('fp16','fp32','fp64','fp8-e4m3','decimal32','decimal64','decimal128','dpd-dec32','dpd-dec64','dpd-dec128')
foreach ($tok in $aliases) {
    $ec = Invoke-Cli @('0','-m',$tok,'--steps','2','-q','--json')
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and $j.format -and $j.steps -eq 2) "alias $tok accepted (ec=$ec)"
}
End-Group

# ------------------------------------------------- 2. engines x all formats
Begin-Group 'engines'
$steps = @('x1.02','x102','mululp','addulp','subulp')
foreach ($tok in $canon) {
    foreach ($g in $steps) {
        $ec = Invoke-Cli @('0','-m',$tok,'-g',$g,'--steps','2','-q','--json')
        $j = Read-Json $script:so
        $okReason = $j -and ($j.reason -eq 'fixed' -or $j.reason -eq 'underflow')
        Check ($ec -eq 0 -and $j -and $j.steps -ge 1 -and $okReason) "$tok -g $g 1..2 steps (ec=$ec reason=$($j.reason))"
    }
}
# dec128 must step by one true 34-digit ULP, not by one stored shortest-form digit.
$wantAdd = '1.' + ('0' * 32) + '1'
$wantSub = '0.' + ('9' * 33)
$ec = Invoke-Cli @('0','-m','dec128','-g','addulp','--steps','1','-f','full','-d','-1','-q','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.final_value -eq $wantAdd) "dec128 addulp exact 1+1e-33 (got $($j.final_value))"
$ec = Invoke-Cli @('0','-m','dec128','-g','subulp','--steps','1','-f','full','-d','-1','-q','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.final_value -eq $wantSub) "dec128 subulp exact 1-1e-33 (got $($j.final_value))"
End-Group

# ------------------------------------------- 3. starts / factors / controls
Begin-Group 'start-factor'
$starts = @('1','-1.5','1e-3','min-normal','min','max-finite','max')
foreach ($a in $starts) {
    $ec = Invoke-Cli @('0','-m','f32','-a',$a,'--steps','2','-q','--json')
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and $j.steps -ge 1 -and $j.reason) "f32 -a $a (ec=$ec)"
}
$ec = Invoke-Cli @('0','-m','f32','-a','0x3f800000','--steps','2','-q','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.steps -eq 2) "f32 raw hex start (ec=$ec)"
$ec = Invoke-Cli @('0','-m','f32','-s','--steps','2','-q','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.steps -eq 2) "f32 -s subnormal start (ec=$ec)"
$factors = @('1.02','2','1.001','0.9','1e-9','1e-12')
foreach ($k in $factors) {
    foreach ($tok in @('f32','fp128','dec128')) {
        $ec = Invoke-Cli @('0','-m',$tok,'-k',$k,'--steps','2','-q','--json')
        $j = Read-Json $script:so
        Check ($ec -eq 0 -and $j -and $j.steps -eq 2) "$tok -k $k steps=2 (ec=$ec)"
    }
}
End-Group

Begin-Group 'display'
$dispTok = @('f32','f16','fp128','dec32','dec128','dpd128')
foreach ($tok in $dispTok) {
    foreach ($f in @('eng','sci','full')) {
        foreach ($d in @('-1','0','6','17')) {
            $ec = Invoke-Cli @('0','-m',$tok,'-f',$f,'-d',$d,'--steps','1','-q','--json')
            $j = Read-Json $script:so
            Check ($ec -eq 0 -and $j -and $j.steps -eq 1) "$tok -f $f -d $d (ec=$ec)"
        }
    }
    foreach ($b in @('hex','bin','off','none')) {
        $ec = Invoke-Cli @('0','-m',$tok,'--bits',$b,'--steps','1','-q','--json')
        $j = Read-Json $script:so
        Check ($ec -eq 0 -and $j -and $j.steps -eq 1) "$tok --bits $b (ec=$ec)"
    }
}
foreach ($lang in @('zh','en')) {
    $ec = Invoke-Cli @('0','-m','f32','--lang',$lang,'--steps','1','-q','--json')
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and $j.steps -eq 1) "--lang $lang (ec=$ec)"
}
End-Group

Begin-Group 'controls'
$ctrl = @(
    @('-t','1','--steps','5'),
    @('--timeout','-1','--steps','2'),
    @('--max-seconds','1','--steps','5'),
    @('--max-seconds','-1','--steps','2'),
    @('--refresh','0','--steps','2'),
    @('--refresh','-5','--steps','2'),
    @('--refresh','100','--steps','2'),
    @('--pin','0','--steps','2'),
    @("--pin",([string]($script:hw - 1)),'--steps','2'),
    @('--boost','--steps','3'),
    @('--preset','iron','--steps','3'),
    @('--iron','--steps','3')
)
foreach ($extra in $ctrl) {
    $pa = @('0','-m','f32') + $extra + @('-q','--json')
    $ec = Invoke-Cli $pa
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and $j.steps -ge 1) "f32 control $($extra -join ' ') (ec=$ec)"
}
foreach ($w in @('1','5')) {
    $ec = Invoke-Cli @('0','-m','f32','--steps','50','--sample-window',$w,'-q','--json')
    $j = Read-Json $script:so
    $has = ($j -and $j.PSObject.Properties.Name -contains 'throughput' -and $j.throughput.window_ms -eq [int]$w)
    Check ($ec -eq 0 -and $has) "sample-window $w carries throughput.window_ms (ec=$ec)"
}
$ec = Invoke-Cli @('--self-test')
$st = Get-Content -LiteralPath $script:so -Raw -ErrorAction SilentlyContinue
Check ($ec -eq 0 -and $st -match 'CHECKS=\d+' -and $st -match 'FAILS=0') "--self-test passes (ec=$ec)"
$ec = Invoke-Cli @('--help')
Check ($ec -eq 0 -and (Get-Item -LiteralPath $script:so).Length -gt 100) "--help exits 0"
$ec = Invoke-Cli @('--lang','en','--help')
Check ($ec -eq 0 -and (Get-Item -LiteralPath $script:so).Length -gt 100) "--lang en --help exits 0"
End-Group

Begin-Group 'invalid'
Expect-Exit2 'missing delay' @('-m','f32','--steps','1')
Expect-Exit2 'unknown option' @('0','-m','f32','--bogus')
Expect-Exit2 'unknown mode' @('0','-m','nope','--steps','1')
Expect-Exit2 'digits 101' @('0','-m','f32','-d','101')
Expect-Exit2 'digits -2' @('0','-m','f32','-d','-2')
Expect-Exit2 'loop -2' @('0','-m','f32','-l','-2')
Expect-Exit2 'loop 1000001' @('0','-m','f32','-l','1000001')
Expect-Exit2 'max-seconds abc' @('0','-m','f32','--max-seconds','abc')
Expect-Exit2 'steps abc' @('0','-m','f32','--steps','abc')
Expect-Exit2 'steps -1' @('0','-m','f32','--steps','-1')
Expect-Exit2 'steps 1000000001' @('0','-m','f32','--steps','1000000001')
Expect-Exit2 'pin out of range' @('0','-m','f32','--pin',([string]$script:hw))
Expect-Exit2 'pin negative' @('0','-m','f32','--pin','-1')
Expect-Exit2 'pin overflow' @('0','-m','f32','--pin','99999999999999999999')
Expect-Exit2 'sample-window negative' @('0','-m','f32','--sample-window','-1','--steps','1','-q')
Expect-Exit2 'refresh abc' @('0','-m','f32','--refresh','abc')
Expect-Exit2 'factor 0' @('0','-m','f32','-k','0')
Expect-Exit2 'factor -1' @('0','-m','f32','-k','-1')
Expect-Exit2 'factor nan' @('0','-m','f32','-k','nan')
Expect-Exit2 'factor inf' @('0','-m','f32','-k','inf')
Expect-Exit2 'start nan' @('0','-m','f32','-a','nan')
Expect-Exit2 'start inf' @('0','-m','f32','-a','inf')
Expect-Exit2 'start bad hex' @('0','-m','f32','-a','0xZZ')
Expect-Exit2 'start and subnormal' @('0','-m','f32','-a','1','-s')
Expect-Exit2 'preset bogus' @('0','-m','f32','--preset','bogus')
Expect-Exit2 'lang bogus' @('0','-m','f32','--lang','fr')
Expect-Exit2 'bits bogus' @('0','-m','f32','--bits','weird')
Expect-Exit2 'fmt bogus' @('0','-m','f32','-f','weird')
Expect-Exit2 'single --only' @('0','-m','f32','--only','f32')
Expect-Exit2 'single -j' @('0','-m','f32','-j','2')
Expect-Exit2 'unknown -g' @('0','-m','f32','-g','bogus')
End-Group

# --------------------------------------------------- 4. standalone modes
Begin-Group 'pairwise-probe'
$pairs = @('dec32,dpd32','dpd32,dec32','dec64,dpd64','dpd64,dec64','f32,tf32','tf32,f32')
foreach ($pr in $pairs) {
    $ec = Invoke-Cli @('--pairwise',$pr,'--json')
    $j = Read-Json $script:so
    $mk = ($pr -split ',')[0]
    if ($mk -eq 'f32' -or $mk -eq 'tf32') {
        $ok = ($ec -eq 0 -and $j -and $j.mode -eq 'pairwise' -and $j.match -is [bool] -and $j.engines.Count -eq 2)
        Check $ok "pairwise $pr reports boolean match (ec=$ec)"
    } else {
        $ok = ($ec -eq 0 -and $j -and $j.mode -eq 'pairwise' -and $j.match -eq $true -and $j.engines.Count -eq 2)
        Check $ok "pairwise $pr MATCH (ec=$ec)"
    }
}
Expect-Exit2 'pairwise non-whitelist' @('--pairwise','f32,f64')
Expect-Exit2 'pairwise single token' @('--pairwise','f32')
Expect-Exit2 'pairwise invalid token' @('--pairwise','f32,nope')
Expect-Exit2 'pairwise with --steps' @('--pairwise','f32,tf32','--steps','5')
Expect-Exit2 'pairwise with --loop' @('--pairwise','f32,tf32','-l','2')
Expect-Exit2 'pairwise with --only' @('--pairwise','f32,tf32','--only','f32')
Expect-Exit2 'pairwise with -j' @('--pairwise','f32,tf32','-j','2')
Expect-Exit2 'pairwise with --pin' @('--pairwise','f32,tf32','--pin','0')
Expect-Exit2 'pairwise with --boost' @('--pairwise','f32,tf32','--boost')
$ec = Invoke-Cli @('--probe','boundaries','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.mode -eq 'probe' -and $j.target -eq 'boundaries' -and $j.cells.Count -eq 32) "probe boundaries 32 cells (ec=$ec)"
Expect-Exit2 'probe bogus target' @('--probe','bogus')
Expect-Exit2 'probe with --steps' @('--probe','boundaries','--steps','5')
Expect-Exit2 'probe with --dump' @('--probe','boundaries','--dump',(Join-Path $TmpDir 'probe.bin'))
Expect-Exit2 'probe with --pin' @('--probe','boundaries','--pin','0')
Expect-Exit2 'probe with --boost' @('--probe','boundaries','--boost')
Expect-Exit2 'probe with --sample-window' @('--probe','boundaries','--sample-window','5')
Expect-Exit2 'probe with -m all' @('0','-m','all','--probe','boundaries','-y')
End-Group

Begin-Group 'dump'
$dumpTok = @('f32','tf32','fp128','dec128')
foreach ($tok in $dumpTok) {
    foreach ($end in @('little','big')) {
        foreach ($packed in $false,$true) {
            foreach ($raw in $false,$true) {
                $fp = Join-Path $TmpDir ("d_{0}_{1}_{2}_{3}.bin" -f $tok,$end,[int]$packed,[int]$raw)
                if (Test-Path -LiteralPath $fp) { Remove-Item -LiteralPath $fp -Force }
                $pa = @('0','-m',$tok,'--steps','5','-q','--dump',$fp,'--dump-endian',$end)
                if ($packed) { $pa += '--dump-packed' }
                if ($raw) { $pa += '--dump-raw' }
                $ec = Invoke-Cli $pa
                $sz = if (Test-Path -LiteralPath $fp) { (Get-Item -LiteralPath $fp).Length } else { 0 }
                $min = if ($raw) { 1 } else { 256 + 5 }
                Check ($ec -eq 0 -and $sz -ge $min) "dump $tok end=$end packed=$packed raw=$raw size=$sz (ec=$ec)"
            }
        }
    }
}
foreach ($tok in @('f32','fp128','dec128')) {
    $ev = Join-Path $TmpDir ("ev_{0}.jsonl" -f $tok)
    if (Test-Path -LiteralPath $ev) { Remove-Item -LiteralPath $ev -Force }
    $ec = Invoke-Cli @('0','-m',$tok,'--steps','5','--dump-events',$ev,'-q')
    $lines = if (Test-Path -LiteralPath $ev) { @(Get-Content -LiteralPath $ev) } else { @() }
    $ok = $false
    if ($ec -eq 0 -and $lines.Count -ge 2) {
        try {
            $first = $lines[0] | ConvertFrom-Json -ErrorAction Stop
            $last = $lines[-1] | ConvertFrom-Json -ErrorAction Stop
            $ok = ($first -ne $null -and $last -ne $null)
        } catch { }
    }
    Check $ok "dump-events $tok writes parseable JSONL (ec=$ec lines=$($lines.Count))"
}
# --compare against a fresh baseline: match true, then a tampered steps value must not match.
$base = Join-Path $TmpDir 'base_f32.json'
$ec = Invoke-Cli @('0','-m','f32','--steps','5','-q','--json')
Copy-Item -LiteralPath $script:so -Destination $base -Force
$ec = Invoke-Cli @('0','-m','f32','--steps','5','--compare',$base,'-q','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.baseline_compare.available -eq $true -and $j.baseline_compare.match -eq $true) "compare matching baseline (ec=$ec)"
$tampered = Join-Path $TmpDir 'base_f32_bad.json'
(Get-Content -LiteralPath $base -Raw) -replace '"steps":5','"steps":99' | Set-Content -LiteralPath $tampered -Encoding utf8
$ec = Invoke-Cli @('0','-m','f32','--steps','5','--compare',$tampered,'-q','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.baseline_compare.available -eq $true -and $j.baseline_compare.match -eq $false) "compare tampered baseline reports mismatch (ec=$ec)"
End-Group

# ---------------------------------------------------------- 5. -m all
Begin-Group 'all-jobs'
$jobCases = @(
    @{spec=$null; want=@($script:hw) * 13},
    @{spec='all'; want=@($script:hw) * 13},
    @{spec='0'; want=@(1,1,1,1,1,1,1,1,1,1,1,1,1)},
    @{spec='1'; want=@(1,1,1,1,1,1,1,1,1,1,1,1,1)},
    @{spec='2'; want=@(2,2,2,2,2,2,2,2,2,2,2,2,2)},
    @{spec='4'; want=@(4,4,4,4,4,4,4,4,4,4,4,4,4)},
    @{spec='8'; want=@(8,8,8,8,8,8,8,8,8,8,8,8,8)},
    @{spec='9'; want=@($script:hw)*13},
    @{spec='1,2'; want=@(1,2,2,2,2,2,2,2,2,2,2,2,2)},
    @{spec='1-4'; want=@(1,2,3,4,4,4,4,4,4,4,4,4,4)},
    @{spec='1-3,2'; want=@(1,2,3,2,2,2,2,2,2,2,2,2,2)},
    @{spec='2,2,2'; want=@(2,2,2,2,2,2,2,2,2,2,2,2,2)},
    @{spec='4-4'; want=@(4,4,4,4,4,4,4,4,4,4,4,4,4)}
)
foreach ($jc in $jobCases) {
    $pa = @('0','-m','all','--steps','1','-q','--json','-y')
    if ($jc.spec) { $pa = @('0','-m','all','-j',$jc.spec,'--steps','1','-q','--json','-y') }
    $ec = Invoke-Cli $pa
    $j = Read-Json $script:so
    $got = if ($j) { @($j.workers) } else { @() }
    $want = @($jc.want)
    $eq = ($got.Count -eq $want.Count) -and (($got -join ',') -eq ($want -join ','))
    Check ($ec -eq 0 -and $eq -and @($j.formats).Count -eq 13) "all -j '$($jc.spec)' workers=$($got -join ',') (ec=$ec)"
}
foreach ($bad in @('4-1','1-','abc','1,',',1','1,,2','1-2-3','1--2','','-1','-2--1')) {
    Expect-Exit2 "all invalid -j $bad" @('0','-m','all','-j',$bad,'--steps','1','-q','-y')
}
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','1,bad','--steps','1','-q','-y')
$badOut = if (Test-Path -LiteralPath $script:so) { (Get-Item -LiteralPath $script:so).Length } else { 0 }
Check ($ec -eq 2 -and $badOut -eq 0) "all invalid -j tail after chain cap exits 2 (ec=$ec bytes=$badOut)"
Expect-Exit2 'all empty --only' @('0','-m','all','--only','','--steps','1','-q','-y')
Expect-Exit2 'all trailing comma --only' @('0','-m','all','--only','f32,','--steps','1','-q','-y')
$ec = Invoke-Cli @('0','-m','all','--only','f32,f32','-j','1','--steps','1','-q','--json','-y')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and @($j.formats).Count -eq 1 -and $j.total_steps -eq 1) "all duplicate --only deduplicated (ec=$ec)"
End-Group

Begin-Group 'all-only-flags'
# all 17 formats in one chain, then each format alone under -m all.
$onlyAll = $canon -join ','
$ec = Invoke-Cli @('0','-m','all','--only',$onlyAll,'-j','2','--steps','1','-q','--json','-y')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and @($j.workers).Count -eq 17 -and @($j.formats).Count -eq 17) "all --only all 17 formats (ec=$ec)"
foreach ($tok in $canon) {
    $ec = Invoke-Cli @('0','-m','all','--only',$tok,'-j','2','--steps','1','-q','--json','-y')
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and @($j.workers).Count -eq 1 -and $j.workers[0] -eq 2 -and @($j.formats).Count -eq 1) "all --only $tok single chain (ec=$ec)"
}
Expect-Exit2 'all --only unknown' @('0','-m','all','--only','f32,nope','--steps','1','-q','-y')
$allCtrl = @(
    @('--pin','0'),
    @('--pin',([string]($script:hw - 1))),
    @('--refresh','0'),
    @('--refresh','10'),
    @('--lang','en'),
    @('-l','2','--steps','1'),
    @('-l','0','--steps','1'),
    @('--sample-window','3','--steps','50')
)
foreach ($extra in $allCtrl) {
    $pa = @('0','-m','all') + $extra + @('--steps','1','-q','--json','-y')
    if ($extra -contains '--steps') {
        # keep the extra --steps if it supplies one; otherwise --steps 1 is already there
    }
    $pa = @('0','-m','all') + $extra + @('-q','--json','-y')
    if ($extra -notcontains '--steps') { $pa += @('--steps','1') }
    $ec = Invoke-Cli $pa
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j) "all control $($extra -join ' ') (ec=$ec)"
}
Expect-Exit2 'all --pin out of range' @('0','-m','all','--pin',([string]$script:hw),'--steps','1','-q','-y')
Expect-Exit2 'all --boost rejected' @('0','-m','all','--boost','--steps','1','-q','-y')
Expect-Exit2 'all --preset iron rejected' @('0','-m','all','--preset','iron','--steps','1','-q','-y')
Expect-Exit2 'all --dump-events rejected' @('0','-m','all','--dump-events',(Join-Path $TmpDir 'all_ev.jsonl'),'--steps','1','-q','-y')
Expect-Exit2 'all -l -1 rejected' @('0','-m','all','-l','-1','--steps','1','-q','-y')
End-Group

Begin-Group 'priority'
$hadPSStyle = $null -ne (Get-Variable PSStyle -ErrorAction SilentlyContinue)
if ($hadPSStyle) { $oldRender = $PSStyle.OutputRendering; $PSStyle.OutputRendering = 'Ansi' }
$prioLevels = @('low','below-normal','normal','above-normal','high','realtime')
foreach ($lv in $prioLevels) {
    $ec = Invoke-Cli @('0','-m','f32','--priority',$lv,'--steps','1','-q','--json')
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and $j.steps -eq 1) "priority $lv single-format accepted (ec=$ec)"
    if ($lv -eq 'high' -or $lv -eq 'realtime') {
        $eraw = if (Test-Path -LiteralPath $script:se) { [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($script:se)) } else { '' }
        Check ($eraw.Contains("$([char]27)[31m") -and $eraw.Contains('[!!!]') -and $eraw.Contains('不稳定')) "priority $lv emits red instability warning"
    }
}
foreach ($pair in @(@('--prio','low'), @('--process-priority','above_normal'), @('--priority','HIGH'))) {
    $ec = Invoke-Cli @('0','-m','f32',$pair[0],$pair[1],'--steps','1','-q','--json')
    $j = Read-Json $script:so
    Check ($ec -eq 0 -and $j -and $j.steps -eq 1) "priority alias $($pair[0]) $($pair[1]) accepted (ec=$ec)"
}
Expect-Exit2 'priority invalid level' @('0','-m','f32','--priority','turbo','--steps','1','-q')
Expect-Exit2 'priority numeric level' @('0','-m','f32','--priority','0','--steps','1','-q')
Expect-Exit2 'priority missing value' @('0','-m','f32','--priority')
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','2','--priority','low','--steps','1','-q','--json','-y')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and @($j.formats).Count -eq 1) "priority low works with -m all (ec=$ec)"
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','2','--priority','high','--steps','1','-q','--json','-y')
$j = Read-Json $script:so
$eraw = if (Test-Path -LiteralPath $script:se) { [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($script:se)) } else { '' }
Check ($ec -eq 0 -and $j -and $eraw.Contains("$([char]27)[31m")) "priority high with -m all emits red warning and still runs (ec=$ec)"
$ec = Invoke-Cli @('--pairwise','dec32,dpd32','--priority','low','--json')
$j = Read-Json $script:so
Check ($ec -eq 0 -and $j -and $j.mode -eq 'pairwise' -and $j.match -eq $true) "priority accepted on pairwise path (ec=$ec)"
if ($hadPSStyle) { $PSStyle.OutputRendering = $oldRender }
End-Group

Begin-Group 'all-live'
$oldLive = $env:EAFRDT_LIVE
$env:EAFRDT_LIVE = '1'
$ec = Invoke-Cli @('2','-m','all','--only','f32,f16','-j','3','--steps','2','--refresh','1','-y')
$raw = Get-Content -LiteralPath $script:so -Raw -ErrorAction SilentlyContinue
$plain = $raw -replace '\x1b\[[0-9;?]*[A-Za-z]',''
$p6 = [Math]::Min($script:hw, 6)
Check ($ec -eq 0 -and $plain -match "w1/$p6" -and $plain -match "w$p6/$p6") "live f32,f16 -j 3 fills the $p6-thread pool (ec=$ec)"
$ec = Invoke-Cli @('1','-m','all','-j','1-4','--steps','1','--refresh','1','-y')
$raw = Get-Content -LiteralPath $script:so -Raw -ErrorAction SilentlyContinue
$plain = $raw -replace '\x1b\[[0-9;?]*[A-Za-z]',''
$poolN = [Math]::Min($script:hw, 1 + 2 + 3 + 4 * 10)
Check ($ec -eq 0 -and $plain -match "w$poolN/$poolN" -and $plain -match '动态领取格式') "live default chain -j 1-4 fills the pool of $poolN threads (ec=$ec)"
$ec = Invoke-Cli @('1','-m','all','--only','f32,f16','-j','1,2','--steps','2','--refresh','1','-y')
$raw = Get-Content -LiteralPath $script:so -Raw -ErrorAction SilentlyContinue
$plain = $raw -replace '\x1b\[[0-9;?]*[A-Za-z]',''
Check ($ec -eq 0 -and $plain -match 'w1/3' -and $plain -match 'w3/3') "live 1->2 task mix fills the 3-thread pool (ec=$ec)"
$env:EAFRDT_LIVE = $oldLive
End-Group

Write-Host ("PARAM_CHECKS={0} PARAM_FAILS={1}" -f $script:checks, $script:fails.Count)
if ($script:fails.Count -gt 0) { exit 1 }
exit 0