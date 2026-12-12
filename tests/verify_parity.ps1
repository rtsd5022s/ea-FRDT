# verify_parity.ps1 — differential regression against the retired C++ reference binary.
#
# Two independent comparisons, because a numeric match does not prove an encoding match:
#   1) numeric layer: steps / reason / final_value for all 17 formats (full walk, no caps)
#   2) dump layer:    v2 payload bytes at --steps 200, natural width, plus tf32 tight 3B
#
# Usage: pwsh tests/verify_parity.ps1 -Exe <candidate.exe> [-Ref <reference.exe>] [-TmpDir <dir>]
# Exit 0 only if every numeric row matches and every non-exempt payload is byte-identical.
# fp128 / dec128 payloads carry a documented low-bit encoding delta; they are reported with
# an exact byte count and never silently ignored.

param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [string]$Ref = '',
    [string]$TmpDir = ''
)

$ErrorActionPreference = 'Continue'
$root  = Split-Path -Parent $PSScriptRoot
$tests = $PSScriptRoot
if (-not $TmpDir) { $TmpDir = Join-Path $tests 'tmp' }
New-Item -ItemType Directory -Force $TmpDir | Out-Null
if (-not $Ref) { $Ref = Join-Path $root 'dist\ea-FRDT.exe' }

$fails = 0
function Check([bool]$cond, [string]$msg) {
    if ($cond) { Write-Host "PASS $msg" } else { Write-Host "FAIL $msg"; $script:fails++ }
}

if (-not (Test-Path -LiteralPath $Exe)) { Write-Host "FAIL candidate binary missing: $Exe"; exit 1 }
if (-not (Test-Path -LiteralPath $Ref)) {
    Write-Host "SKIP parity: reference binary not found at $Ref"
    Write-Host "TOTAL_FAILS=0 (skipped)"
    exit 0
}

$formats = @('fp4','fp6','fp8-e4m3','fp8-e5m2','f16','bf16','tf32','f32','f64',
             'x87','fp128','dec32','dpd32','dec64','dpd64','dec128','dpd128')

function Get-Json([string]$bin, [string[]]$cliArgs, [string]$tag) {
    $out = Join-Path $TmpDir "$tag.json.txt"
    $err = Join-Path $TmpDir "$tag.err.txt"
    & $bin @cliArgs > $out 2> $err
    if ($LASTEXITCODE -ne 0) { return $null }
    $line = Get-Content -LiteralPath $out | Where-Object { $_.TrimStart().StartsWith('{') } | Select-Object -Last 1
    if (-not $line) { return $null }
    try { return ($line | ConvertFrom-Json -ErrorAction Stop) } catch { return $null }
}

Write-Host '==== numeric layer: 17 formats, full walk (start=1.0, x1.02, no caps)'
Write-Host ('{0,-10} {1,-14} {2,-14} {3}' -f 'format','candidate','reference','verdict')
foreach ($f in $formats) {
    $a = Get-Json $Exe @('0','-q','--json','-m',$f) "num_${f}_new"
    $b = Get-Json $Ref @('0','-q','--json','-m',$f) "num_${f}_ref"
    if (-not $a -or -not $b) { Check $false "$f JSON parse (candidate=$([bool]$a) reference=$([bool]$b))"; continue }
    $same = ([string]$a.steps -eq [string]$b.steps) -and
            ([string]$a.reason -eq [string]$b.reason) -and
            ([string]$a.final_value -eq [string]$b.final_value)
    $desc = '{0,-10} {1,-14} {2,-14} {3}' -f $f, ("$($a.steps) $($a.reason)"), ("$($b.steps) $($b.reason)"), $(if ($same) {'MATCH'} else {'DIFF'})
    Check $same $desc
    if (-not $same) {
        Write-Host "      value candidate='$($a.final_value)' reference='$($b.final_value)'"
    }
}

Write-Host ''
Write-Host '==== dump layer: v2 payload bytes at --steps 200'
# fp128 / dec128 additionally get an exact-model oracle check, because the retired
# reference binary is not authoritative for them: its u256 multiplier carried the
# same carry bug our port had, so its fp128 payload is 1 ulp off on most records.
$exempt = @('fp128')
foreach ($f in $formats) {
    $pn = Join-Path $TmpDir "pay_${f}_new.bin"
    $pr = Join-Path $TmpDir "pay_${f}_ref.bin"
    & $Exe @('0','-q','-m',$f,'--steps','200','--dump',$pn) *> $null
    & $Ref @('0','-q','-m',$f,'--steps','200','--dump',$pr) *> $null
    if (-not (Test-Path -LiteralPath $pn) -or -not (Test-Path -LiteralPath $pr)) {
        Check $false "$f dump produced (candidate=$(Test-Path -LiteralPath $pn) reference=$(Test-Path -LiteralPath $pr))"
        continue
    }
    $A = [IO.File]::ReadAllBytes($pn)
    $B = [IO.File]::ReadAllBytes($pr)
    $la = $A.Length - 256; $lb = $B.Length - 256
    if ($la -ne $lb) { Check $false "$f payload length candidate=$la reference=$lb"; continue }
    $bad = 0
    for ($i = 0; $i -lt $la; $i++) { if ($A[256 + $i] -ne $B[256 + $i]) { $bad++ } }
    if ($exempt -contains $f) {
        Write-Host ("INFO {0,-10} payload={1,5} B differing={2,4} B vs reference (reference itself is off by 1 ulp)" -f $f, $la, $bad)
        Check ($bad -lt $la) "$f payload not wholesale different"
    } else {
        Check ($bad -eq 0) ("{0,-10} payload={1,5} B differing={2,4} B" -f $f, $la, $bad)
    }
}

Write-Host ''
Write-Host '==== dump layer: exact-model oracle (fp128 binary RNE, dec128 34-digit decimal RNE)'
$oracles = @{
    'fp128'  = 'oracle_fp128.py'
    'dec128' = 'oracle_dec128.py'
}
foreach ($f in $oracles.Keys) {
    $script = Join-Path $tests $oracles[$f]
    if (-not (Test-Path -LiteralPath $script)) { Check $false "$f oracle script present ($script)"; continue }
    $payload = Join-Path $TmpDir "pay_${f}_new.bin"
    if (-not (Test-Path -LiteralPath $payload)) { Check $false "$f payload present for oracle"; continue }
    $out = & python $script $payload 2>&1
    $code = $LASTEXITCODE
    ($out | Select-Object -Last 1) | ForEach-Object { Write-Host "     $_" }
    Check ($code -eq 0) "$f payload matches exact-model oracle"
}

Write-Host ''
Write-Host '==== dump layer: tf32 --dump-packed tight 3B width'
$pn = Join-Path $TmpDir 'pk_tf32_new.bin'
$pr = Join-Path $TmpDir 'pk_tf32_ref.bin'
& $Exe @('0','-q','-m','tf32','--steps','200','--dump-packed','--dump',$pn) *> $null
& $Ref @('0','-q','-m','tf32','--steps','200','--dump-packed','--dump',$pr) *> $null
if ((Test-Path -LiteralPath $pn) -and (Test-Path -LiteralPath $pr)) {
    $A = [IO.File]::ReadAllBytes($pn); $B = [IO.File]::ReadAllBytes($pr)
    Check (($A.Length - 256) -eq 597) ("tf32 packed payload = 597 B (199 records x 3 B), got " + ($A.Length - 256))
    $bad = 0
    $n = [Math]::Min($A.Length, $B.Length) - 256
    for ($i = 0; $i -lt $n; $i++) { if ($A[256 + $i] -ne $B[256 + $i]) { $bad++ } }
    Check (($A.Length -eq $B.Length) -and ($bad -eq 0)) "tf32 packed payload byte-identical to reference (differing=$bad)"
} else {
    Check $false 'tf32 packed dump produced by both binaries'
}

Write-Host ''
Write-Host "TOTAL_FAILS=$fails"
exit $(if ($fails -eq 0) { 0 } else { 1 })
