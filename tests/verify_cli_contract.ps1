# CLI behavioral contract verifier (Windows local regression; complements verify_endian/raw).
# Locks the B1-B7 fixes and the JSON/exit-code contract that the geometry verifiers do not
# cover. All cases are fast: limited by a short timeout or by the tiny f32 chain.
# stdout/stderr are redirected to disk before reading, avoiding the native pipe deadlock
# seen when a child blocks on flush while a parent synchronously reads the pipe.
#
# Exit code 0 = CONTRACT_FAILS=0; 1 = at least one FAIL.
param(
    [Parameter(Mandatory = $true)][string]$Exe,
    [Parameter(Mandatory = $true)][string]$TmpDir
)

$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force $TmpDir | Out-Null
$fails = New-Object System.Collections.Generic.List[string]
$checks = 0

function Invoke-Cli([string[]]$pa, [string]$so, [string]$se) {
    if (Test-Path -LiteralPath $so) { Remove-Item -LiteralPath $so -Force }
    if (Test-Path -LiteralPath $se) { Remove-Item -LiteralPath $se -Force }
    & $Exe @pa 1>$so 2>$se
    return $LASTEXITCODE
}
function Check($cond, [string]$msg) {
    $script:checks++
    $ok = [bool]$cond
    Write-Host ("{0} {1}" -f ($(if ($ok) { 'PASS' } else { 'FAIL' })), $msg)
    if (-not $ok) { $script:fails.Add($msg) }
}

# A. Single format rejects -l/--loop (guard B1): ec=2, empty stdout.
$ec = Invoke-Cli @('0','-m','f32','-l','2','--json') (Join-Path $TmpDir 'ca.json') (Join-Path $TmpDir 'ca.err')
$caOut = if (Test-Path (Join-Path $TmpDir 'ca.json')) { (Get-Item (Join-Path $TmpDir 'ca.json')).Length } else { -1 }
Check ($ec -eq 2)            "A1 single-format -l 2 exits 2 (got $ec)"
Check ($caOut -eq 0)         "A2 single-format -l 2 keeps stdout empty (bytes=$caOut)"

# B. Single format rejects --only and -j (guard B3): ec=2, empty stdout.
$ec = Invoke-Cli @('0','-m','f32','--only','f32,f64') (Join-Path $TmpDir 'cb.json') (Join-Path $TmpDir 'cb.err')
$cbOut = if (Test-Path (Join-Path $TmpDir 'cb.json')) { (Get-Item (Join-Path $TmpDir 'cb.json')).Length } else { -1 }
Check ($ec -eq 2)            "B1 single-format --only exits 2 (got $ec)"
Check ($cbOut -eq 0)         "B2 single-format --only keeps stdout empty (bytes=$cbOut)"
$ec = Invoke-Cli @('0','-m','f32','-j','0') (Join-Path $TmpDir 'cc.json') (Join-Path $TmpDir 'cc.err')
$ccOut = if (Test-Path (Join-Path $TmpDir 'cc.json')) { (Get-Item (Join-Path $TmpDir 'cc.json')).Length } else { -1 }
Check ($ec -eq 2)            "B3 single-format -j 0 exits 2 (got $ec)"
Check ($ccOut -eq 0)         "B4 single-format -j 0 keeps stdout empty (bytes=$ccOut)"

# B5. --mode is the documented long alias of -m (help and PARAMETERS both list it).
$ec = Invoke-Cli @('--mode','f32','-q','--steps','3','0') (Join-Path $TmpDir 'cb5.out') (Join-Path $TmpDir 'cb5.err')
$cb5 = if (Test-Path (Join-Path $TmpDir 'cb5.out')) { Get-Content (Join-Path $TmpDir 'cb5.out') -Raw } else { '' }
Check ($ec -eq 0)                "B5 --mode accepted as alias of -m (got $ec)"
Check ($cb5 -match 'fixed-steps') "B6 --mode run reports fixed-steps"
Check ($cb5 -match '总计 3 步|total 3 steps') "B7 -q keeps the footer with the step count"

# C. Healthy f32 overflow: ec=0, one parseable JSON object, no warning markers on stdout.
$ec = Invoke-Cli @('0','-m','f32','--json') (Join-Path $TmpDir 'cd.json') (Join-Path $TmpDir 'cd.err')
$cdRaw = Get-Content (Join-Path $TmpDir 'cd.json') -Raw
$cd = $null
$parses = $false
try { $cd = $cdRaw | ConvertFrom-Json -ErrorAction Stop; $parses = $true } catch { }
Check ($ec -eq 0)            "C1 f32 overflow exits 0 (got $ec)"
Check ($parses)              "C2 f32 --json parses"
Check ($parses -and $cd.reason -eq 'overflow')  "C3 f32 reason=overflow (got $($cd.reason))"
Check ($parses -and [long]$cd.steps -gt 0)       "C4 f32 steps>0 (got $($cd.steps))"
Check (-not $cdRaw.Contains('[!!!]') -and -not $cdRaw.Contains('[!]')) "C5 stdout has no warning marker"
Check ($parses -and -not [string]::IsNullOrWhiteSpace($cd.system.compiler)) "C6 system.compiler present ($($cd.system.compiler))"
$phys = $cd.system.physical_threads
Check ($parses -and $null -ne $phys -and $phys.GetType().IsPrimitive -and [double]$phys -ge 0) "C7 system.physical_threads numeric ($phys)"
Check ($parses -and $cd.system.hires_timer -ne $null) "C8 system.hires_timer reported"
Check ($parses -and $cd.baseline_compare.available -eq $false) "C9 baseline_compare absent => available=false"

# D. Descending factor underflow (B7): reason=underflow, final_value exactly "0", no broken exponent.
$ec = Invoke-Cli @('0','-m','f32','-k','0.5','--json') (Join-Path $TmpDir 'ce.json') (Join-Path $TmpDir 'ce.err')
$ce = $null; try { $ce = (Get-Content (Join-Path $TmpDir 'ce.json') -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
Check ($ec -eq 0)            "D1 f32 -k 0.5 exits 0 (got $ec)"
Check ($ce -and $ce.reason -eq 'underflow')       "D2 reason=underflow (got $($ce.reason))"
Check ($ce -and $ce.final_value -eq '0')          "D3 final_value=0 (got '$($ce.final_value)')"
Check ($ce -and $ce.final_value -notmatch 'infe') "D4 final_value has no malformed exponent"

# E. -m all subset with -y: ec=0, machine JSON, mode=all, at least one worker.
$ec = Invoke-Cli @('1','-t','1','-q','-m','all','--only','f32,dec32','-y','--json') (Join-Path $TmpDir 'cf.json') (Join-Path $TmpDir 'cf.err')
$cf = $null; try { $cf = (Get-Content (Join-Path $TmpDir 'cf.json') -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
Check ($ec -eq 0)            "E1 all subset -y exits 0 (got $ec)"
Check ($cf -and $cf.mode -eq 'all')               "E2 mode=all"
Check ($cf -and @($cf.workers).Count -ge 1)       "E3 workers present"
Check ($cf -and $cf.system -ne $null)              "E4 all JSON carries system block"

# F. Critical DPD warning routing (B4/B6): stdout stays pure JSON; the [!!!] goes to stderr.
$ec = Invoke-Cli @('1','-t','1','-q','-m','all','--only','dpd32','-y','--json') (Join-Path $TmpDir 'cg.json') (Join-Path $TmpDir 'cg.err')
$cgRaw = Get-Content (Join-Path $TmpDir 'cg.json') -Raw
$cg = $null; try { $cg = $cgRaw | ConvertFrom-Json -ErrorAction Stop } catch { }
$cgErr = if (Test-Path (Join-Path $TmpDir 'cg.err')) { Get-Content (Join-Path $TmpDir 'cg.err') -Raw } else { '' }
Check ($ec -eq 0)            "F1 dpd32 all -y exits 0 (got $ec)"
Check ($cg -ne $null)        "F2 stdout parses as pure JSON"
Check (-not $cgRaw.Contains('[!!!]'))  "F3 stdout contains no [!!!]"
Check ($cgErr.Contains('[!!!]'))      "F4 [!!!] warning routed to stderr"

# G. packed active bit (0x0B) in the v2 header (B5): tf32 actually shrinks -> 1; f32 does not -> 0.
$tfPack = Join-Path $TmpDir 'cgtf32.bin'
$f32Pack = Join-Path $TmpDir 'cgf32.bin'
Invoke-Cli @('1','-t','1','-m','tf32','--dump',$tfPack,'--dump-packed') (Join-Path $TmpDir 'gh.out') (Join-Path $TmpDir 'gh.err') | Out-Null
Invoke-Cli @('1','-t','1','-m','f32','--dump',$f32Pack,'--dump-packed') (Join-Path $TmpDir 'gi.out') (Join-Path $TmpDir 'gi.err') | Out-Null
$tfB = if (Test-Path -LiteralPath $tfPack) { [IO.File]::ReadAllBytes($tfPack) } else { $null }
$f32B = if (Test-Path -LiteralPath $f32Pack) { [IO.File]::ReadAllBytes($f32Pack) } else { $null }
Check ($tfB -and $tfB[0x0B] -eq 1)  "G1 tf32 packed active bit 0x0B=1 (got $($(if($tfB){$tfB[0x0B]}else{'missing'})))"
Check ($f32B -and $f32B[0x0B] -eq 0) "G2 f32 packed inactive bit 0x0B=0 (got $($(if($f32B){$f32B[0x0B]}else{'missing'})))"

# H. help/schema drift guard: new CLI switches must appear in the bilingual help text.
& $Exe --help 1>(Join-Path $TmpDir 'help.txt') 2>$null
$helpTxt = if (Test-Path (Join-Path $TmpDir 'help.txt')) { Get-Content (Join-Path $TmpDir 'help.txt') -Raw } else { '' }
Check ($helpTxt.Contains('--compare')) "H1 help documents --compare"
Check ($helpTxt.Contains('--max-seconds'))  "H2 help documents --max-seconds"
Check ($helpTxt.Contains('--preset'))       "H3 help documents --preset iron / --iron"
Check ($helpTxt.Contains('--pairwise'))     "H4 help documents --pairwise"
Check ($helpTxt.Contains('--sample-window')) "H5 help documents --sample-window"
Check ($helpTxt.Contains('--probe'))        "H6 help documents --probe boundaries"
Check ($helpTxt.Contains('--priority'))     "H7 help documents --priority"

# I. W2 opt-in features (all default-off; natural-termination baseline must stay untouched):
#    --self-test, --steps fixed cap, single-only --pin guard, --dump-events JSONL trace.
$stOut = Join-Path $TmpDir 'self.txt'
& $Exe --self-test 1>$stOut 2>$null
$stEc = $LASTEXITCODE
$stTxt = if (Test-Path $stOut) { Get-Content $stOut -Raw } else { '' }
Check ($stEc -eq 0) "I1 --self-test exits 0 (got $stEc)"
Check ($stTxt -match 'FAILS=0') "I2 --self-test reports FAILS=0"

$fx = Join-Path $TmpDir 'fx.json'
$ec = Invoke-Cli @('0','-m','f32','--steps','50','--json') $fx (Join-Path $TmpDir 'fx.err')
$fxj = $null; try { $fxj = (Get-Content $fx -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
Check ($ec -eq 0) "I3 --steps 50 exits 0 (got $ec)"
Check ($fxj -and $fxj.reason -eq 'fixed') "I4 fixed run reason=fixed"
Check ($fxj -and [long]$fxj.steps -eq 50) "I5 fixed run steps==50"
Check ($fxj -and $fxj.params.fixed_steps -eq '50') "I6 params.fixed_steps reported"

$ec = Invoke-Cli @('0','-m','f32','--steps','abc') (Join-Path $TmpDir 'i7o') (Join-Path $TmpDir 'i7e')
Check ($ec -eq 2) "I7 invalid --steps exits 2 (got $ec)"

# I8 pins the all-mode worker pool: --pin is accepted there and distributes one
# core per worker from the given base. The gate that survives is --boost.
$i8 = Join-Path $TmpDir 'i8o'
$ec = Invoke-Cli @('1','-m','all','--only','f32','--pin','0','-y','--steps','4') $i8 (Join-Path $TmpDir 'i8e')
$i8t = if (Test-Path $i8) { Get-Content $i8 -Raw } else { '' }
Check ($ec -eq 0) "I8 -m all + --pin accepted (got $ec)"
Check ($i8t.Contains('绑核') -or $i8t.Contains('affinity')) "I8b -m all + --pin announces the per-thread mapping"

$ec = Invoke-Cli @('1','-m','all','--only','f32','--boost','-y','--steps','4') (Join-Path $TmpDir 'i8co') (Join-Path $TmpDir 'i8ce')
Check ($ec -eq 2) "I8c -m all + --boost still rejected (got $ec)"

$ev = Join-Path $TmpDir 'w2events.jsonl'
if (Test-Path $ev) { Remove-Item $ev -Force }
$ec = Invoke-Cli @('0','-m','f32','--steps','20','--dump-events',$ev) (Join-Path $TmpDir 'i9o') (Join-Path $TmpDir 'i9e')
$evLines = if (Test-Path $ev) { @(Get-Content $ev) } else { @() }
Check ($ec -eq 0) "I9 --dump-events run exits 0 (got $ec)"
Check ($evLines.Count -eq 2) "I10 JSONL has exactly start+exit (lines=$($evLines.Count))"
Check ($evLines.Count -eq 2 -and $evLines[0] -match '"event":"start"' -and $evLines[1] -match '"event":"exit"') "I11 JSONL order start then exit"

# J. W3-B3: --preset iron / --iron + --max-seconds (opt-in; iron fires as timeout, never a new reason enum).
$j1 = Join-Path $TmpDir 'j1.json'
$ec = Invoke-Cli @('0','-m','f32','--steps','30','--preset','iron','--json') $j1 (Join-Path $TmpDir 'j1.err')
$j1j = $null; try { $j1j = (Get-Content $j1 -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
$j1err = if (Test-Path (Join-Path $TmpDir 'j1.err')) { Get-Content (Join-Path $TmpDir 'j1.err') -Raw } else { '' }
Check ($ec -eq 0) "J1 iron fixed run exits 0 (got $ec)"
Check ($j1j -and $j1j.reason -eq 'fixed') "J2 iron fixed reason=fixed"
Check ($j1j -and [long]$j1j.steps -eq 30) "J3 iron fixed steps==30"
Check ($j1j -and $j1j.params.preset -eq 'iron') "J4 params.preset=iron (got $($j1j.params.preset))"
Check ($j1j -and [long]$j1j.params.max_seconds -eq 60) "J5 iron default max_seconds=60 (got $($j1j.params.max_seconds))"
Check ($j1err.Contains('[iron]')) "J6 iron advisory line routed to stderr"

$ec = Invoke-Cli @('0','-m','f32','--preset','bogus') (Join-Path $TmpDir 'j7o') (Join-Path $TmpDir 'j7e')
Check ($ec -eq 2) "J7 invalid --preset exits 2 (got $ec)"
$ec = Invoke-Cli @('1','-m','all','--only','f32','--preset','iron','-y') (Join-Path $TmpDir 'j8o') (Join-Path $TmpDir 'j8e')
Check ($ec -eq 2) "J8 -m all + --preset iron rejected ec=2 (got $ec)"
$ec = Invoke-Cli @('0','-m','f32','--max-seconds','abc') (Join-Path $TmpDir 'j9o') (Join-Path $TmpDir 'j9e')
Check ($ec -eq 2) "J9 invalid --max-seconds exits 2 (got $ec)"
$jdef = Join-Path $TmpDir 'jdef.json'
Invoke-Cli @('0','-m','f32','--json') $jdef (Join-Path $TmpDir 'jdef.err') | Out-Null
$jdefj = $null; try { $jdefj = (Get-Content $jdef -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
Check ($jdefj -and $jdefj.params.preset -eq 'default') "J10 default preset=default (got $($jdefj.params.preset))"
Check ($jdefj -and [long]$jdefj.params.max_seconds -eq 0) "J11 default max_seconds=0 (got $($jdefj.params.max_seconds))"

# K. W3-C3: --pairwise A,B minimal same-start dual-engine compare (standalone early path).
$k1 = Join-Path $TmpDir 'k1.txt'
$ec = Invoke-Cli @('--pairwise','dec32,dpd32') $k1 (Join-Path $TmpDir 'k1.err')
$k1txt = if (Test-Path $k1) { Get-Content $k1 -Raw } else { '' }
Check ($ec -eq 0) "K1 dec32/dpd32 pairwise exits 0 (got $ec)"
Check ($k1txt.Contains('MATCH')) "K2 dec32/dpd32 verdict MATCH (baseline steps agree)"
$k2 = Join-Path $TmpDir 'k2.json'
$ec = Invoke-Cli @('--pairwise','f32,tf32','--json') $k2 (Join-Path $TmpDir 'k2.err')
$k2j = $null; try { $k2j = (Get-Content $k2 -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
Check ($ec -eq 0 -and $k2j) "K3 f32/tf32 pairwise JSON exits 0 and parses (got $ec)"
Check ($k2j -and $k2j.mode -eq 'pairwise') "K4 pairwise mode=pairwise"
Check ($k2j -and @($k2j.engines).Count -eq 2) "K5 pairwise reports exactly two engines"
Check ($k2j -and ($null -ne $k2j.match)) "K6 pairwise emits boolean match flag"
$ec = Invoke-Cli @('--pairwise','f32,f64') (Join-Path $TmpDir 'k7o') (Join-Path $TmpDir 'k7e')
Check ($ec -eq 2) "K7 non-whitelist pair rejected ec=2 (got $ec)"
$ec = Invoke-Cli @('--pairwise','f32') (Join-Path $TmpDir 'k8o') (Join-Path $TmpDir 'k8e')
Check ($ec -eq 2) "K8 single token pair rejected ec=2 (got $ec)"
$ec = Invoke-Cli @('--pairwise','dec32,dpd32','--steps','5') (Join-Path $TmpDir 'k9o') (Join-Path $TmpDir 'k9e')
Check ($ec -eq 2) "K9 pairwise + --steps rejected ec=2 (got $ec)"

# L. W3-B5/C1: --sample-window throughput distribution (default-off, default JSON shape unchanged)
#    and --probe boundaries fixed-step batch table (standalone).
$l1 = Join-Path $TmpDir 'l1.json'
$ec = Invoke-Cli @('0','-m','f32','--json','--sample-window','5') $l1 (Join-Path $TmpDir 'l1.err')
$l1j = $null; try { $l1j = (Get-Content $l1 -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
Check ($ec -eq 0 -and $l1j) "L1 sample-window run exits 0 and parses (got $ec)"
Check ($l1j -and [long]$l1j.throughput.window_ms -eq 5) "L2 throughput.window_ms=5 (got $($l1j.throughput.window_ms))"
Check ($l1j -and $null -ne $l1j.throughput.min -and $null -ne $l1j.throughput.p95) "L3 throughput carries min/p95 fields"
$ldef = Join-Path $TmpDir 'ldef.json'
Invoke-Cli @('0','-m','f32','--json') $ldef (Join-Path $TmpDir 'ldef.err') | Out-Null
$ldefRaw = Get-Content $ldef -Raw
Check (-not $ldefRaw.Contains('throughput')) "L4 default run omits throughput block (default-off shape unchanged)"
$ec = Invoke-Cli @('0','-m','f32','--sample-window','abc') (Join-Path $TmpDir 'l5o') (Join-Path $TmpDir 'l5e')
Check ($ec -eq 2) "L5 invalid --sample-window exits 2 (got $ec)"
$l6 = Join-Path $TmpDir 'l6.json'
$ec = Invoke-Cli @('--probe','boundaries','--json') $l6 (Join-Path $TmpDir 'l6.err')
$l6j = $null; try { $l6j = (Get-Content $l6 -Raw) | ConvertFrom-Json -ErrorAction Stop } catch { }
Check ($ec -eq 0 -and $l6j) "L6 probe boundaries JSON exits 0 and parses (got $ec)"
Check ($l6j -and $l6j.mode -eq 'probe' -and $l6j.target -eq 'boundaries') "L7 probe mode/target=boundaries"
Check ($l6j -and @($l6j.cells).Count -eq 32) "L8 probe batch has 8 formats x 4 boundaries = 32 cells (got $(@($l6j.cells).Count))"
$ec = Invoke-Cli @('--probe','bogus') (Join-Path $TmpDir 'l9o') (Join-Path $TmpDir 'l9e')
Check ($ec -eq 2) "L9 unknown probe target rejected ec=2 (got $ec)"
$ec = Invoke-Cli @('--probe','boundaries','--steps','5') (Join-Path $TmpDir 'l10o') (Join-Path $TmpDir 'l10e')
Check ($ec -eq 2) "L10 probe + --steps rejected ec=2 (got $ec)"

# M. Human-readable display contract: the rich cards appear only in interactive
#    runs; --quiet stays terse; -m all keeps its table plus totals.
$m1 = Join-Path $TmpDir 'm1.out'
$ec = Invoke-Cli @('0','-m','f32','--steps','20') $m1 (Join-Path $TmpDir 'm1.err')
$m1t = if (Test-Path $m1) { Get-Content $m1 -Raw } else { '' }
Check ($ec -eq 0) "M1 interactive run exits 0 (got $ec)"
Check ($m1t.Contains('engine'))            "M2 interactive run prints the engine card"
Check ($m1t.Contains('steps/s'))           "M3 interactive run reports throughput"
Check ($m1t -match '总计 20 步|TOTAL 20 steps') "M4 interactive run keeps the footer count"
Check ($m1t.Contains('summary') -and $m1t.Contains('reason')) "M5 interactive run prints the summary card"
Check ($m1t.Contains('0x'))                "M6 interactive run shows the start bit pattern"

$m7 = Join-Path $TmpDir 'm7.out'
$ec = Invoke-Cli @('0','-m','f32','--steps','20','-q') $m7 (Join-Path $TmpDir 'm7.err')
$m7t = if (Test-Path $m7) { Get-Content $m7 -Raw } else { '' }
Check ($ec -eq 0 -and -not $m7t.Contains('engine') -and -not $m7t.Contains('summary')) "M7 --quiet suppresses both cards"
Check ($m7t -match '总计 20 步|TOTAL 20 steps') "M8 --quiet still prints the footer"

$m9 = Join-Path $TmpDir 'm9.out'
$ec = Invoke-Cli @('1','-t','1','-q','-m','all','--only','f32,dec32','-y','--json') $m9 (Join-Path $TmpDir 'm9.err')
$m9t = if (Test-Path $m9) { Get-Content $m9 -Raw } else { '' }
Check ($ec -eq 0 -and $m9t.TrimStart().StartsWith('{')) "M9 all-mode JSON unaffected by display work"

$m10 = Join-Path $TmpDir 'm10.out'
$ec = Invoke-Cli @('1','-t','1','-m','all','--only','f32','-y') $m10 (Join-Path $TmpDir 'm10.err')
$m10t = if (Test-Path $m10) { Get-Content $m10 -Raw } else { '' }
Check ($ec -eq 0 -and $m10t.Contains('engine') -and $m10t.Contains('total')) "M10 all-mode human table prints header and totals"
Check ($m10t -match 'worker') "M11 all-mode announces its worker count up front"

# M12-M14: the all-mode live block. EAFRDT_LIVE forces the TTY path on for a
# redirected run (the only way a script can observe the block), and forcing it
# off reproduces what a pipe sees.
$m12 = Join-Path $TmpDir 'm12.out'
$env:EAFRDT_LIVE = '1'
$ec = Invoke-Cli @('20','-m','all','--only','f16','-j','1','--steps','24','-y','--refresh','100') $m12 (Join-Path $TmpDir 'm12.err')
$env:EAFRDT_LIVE = $null
$m12t = if (Test-Path $m12) { Get-Content $m12 -Raw } else { '' }
$esc = [char]27
$m12p = $m12t -replace ("$esc\[[0-9;]*[A-Za-z]"), ''
Check ($ec -eq 0 -and $m12p -match '\[\s*\d+\]\s*FP16\s+w\d+/\d+') "M12 all-mode live block prints one line per thread"
Check ($m12p -match 'FP16\s+w\d+/\d+\s+(c\d\d\*?|--)\s+= [0-9]' -and $m12p -match 'steps/s') "M13 live line carries core, value and throughput"
Check ($m12t -match "format\s+engine" -and $m12t -match '(?m)^FP16\s') "M14 final table still prints after the live block"

$m15 = Join-Path $TmpDir 'm15.out'
$env:EAFRDT_LIVE = '0'
$ec = Invoke-Cli @('0','-m','all','--only','f16','-j','1','--steps','24','-y','--refresh','100') $m15 (Join-Path $TmpDir 'm15.err')
$env:EAFRDT_LIVE = $null
$m15t = if (Test-Path $m15) { Get-Content $m15 -Raw } else { '' }
Check ($ec -eq 0 -and $m15t.Contains('实时块关闭')) "M15 redirected stdout disables the live block"
Check (-not $m15t.Contains([char]27 + '[1A')) "M16 redirected stdout emits no cursor-up escape"

$m17 = Join-Path $TmpDir 'm17.out'
$env:EAFRDT_LIVE = '1'
$ec = Invoke-Cli @('20','-m','all','--only','f16','-j','2','--steps','24','-y','--pin','0','--refresh','100') $m17 (Join-Path $TmpDir 'm17.err')
$env:EAFRDT_LIVE = $null
$m17t = if (Test-Path $m17) { Get-Content $m17 -Raw } else { '' }
$m17p = $m17t -replace ("$esc\[[0-9;]*[A-Za-z]"), ''
Check ($ec -eq 0 -and $m17p -match 'FP16\s+w1/2\s+c00') "M17 pinned worker rows carry their assigned core"
Check ($m17p -match 'FP16\s+w2/2\s+c01') "M18 second worker takes the next core"

# M19-M22: -m all walks the chain format by format. Only one format owns the
# workers at a time, the next format starts after the previous one ended, and
# the live loop must leave as soon as the workers do instead of sleeping out
# the whole refresh interval.
$m19 = Join-Path $TmpDir 'm19.out'
$env:EAFRDT_LIVE = '1'
$ec = Invoke-Cli @('1','-m','all','--only','f32,f16','-j','1','--steps','24','-y','--refresh','20') $m19 (Join-Path $TmpDir 'm19.err')
$env:EAFRDT_LIVE = $null
$m19t = if (Test-Path $m19) { Get-Content $m19 -Raw } else { '' }
$m19p = $m19t -replace ("$esc\[[0-9;]*[A-Za-z]"), ''
Check ($ec -eq 0 -and $m19p.Contains('线程池') -and $m19p.Contains('动态领取格式')) "M19 live block renders the dynamic worker pool"
Check ($m19p -match 'FP32\s+w\d+/2' -and $m19p -match 'FP16\s+w\d+/2') "M20 both formats run concurrently in the pool without a barrier"
Check ($m19p.Contains('不等其他格式结束') -and $m19p.Contains('无格式屏障')) "M21 all-mode announces the no-barrier dynamic queue"

$m22 = Join-Path $TmpDir 'm22.out'
$env:EAFRDT_LIVE = '1'
$sw = [Diagnostics.Stopwatch]::StartNew()
$ec = Invoke-Cli @('0','-m','all','--only','f16','--steps','24','-y') $m22 (Join-Path $TmpDir 'm22.err')
$m22ms = $sw.ElapsedMilliseconds
$env:EAFRDT_LIVE = $null
Check ($ec -eq 0 -and $m22ms -lt 900) "M22 live block does not hold the join for a whole refresh interval (ms=$m22ms)"

# M23-M24: -m all hard-pins every worker by default. Worker k of each format
# binds to core (base + k) % logical cores with base 0 unless --pin shifts it,
# and the live block must show the assigned core without a mismatch mark.
$m23 = Join-Path $TmpDir 'm23.out'
$env:EAFRDT_LIVE = '1'
$ec = Invoke-Cli @('0.5','-m','all','--only','f16','-j','2','--steps','100','-y','--refresh','20') $m23 (Join-Path $TmpDir 'm23.err')
$env:EAFRDT_LIVE = $null
$m23t = if (Test-Path $m23) { Get-Content $m23 -Raw } else { '' }
$m23p = $m23t -replace ("$esc\[[0-9;]*[A-Za-z]"), ''
Check ($ec -eq 0 -and $m23p.Contains('强绑核')) "M23 all-mode hard-pins workers by default and announces the mapping"
Check ($m23p -match 'FP16\s+w1/2\s+c00\s' -and $m23p -match 'FP16\s+w2/2\s+c01\s' -and $m23p -notmatch 'c00\*|c01\*') "M24 pinned worker rows stay on their cores with no mismatch mark"

# M25-M26: -j accepts inclusive ranges (a-b) as well as comma-separated counts.
$m25 = Join-Path $TmpDir 'm25.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32,f16,f64,fp128','-j','1-4','--steps','1','-q','--json') $m25 (Join-Path $TmpDir 'm25.err')
$m25t = if (Test-Path $m25) { Get-Content $m25 -Raw } else { '' }
$m25w = ''
if ($m25t) { try { $m25w = ((($m25t | ConvertFrom-Json).workers) -join ',') } catch { $m25w = 'parse-error' } }
Check ($ec -eq 0 -and $m25w -eq '1,2,3,4') "M25 -j 1-4 expands to an inclusive per-format range (workers=$m25w)"
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','4-1','--steps','1','-q') (Join-Path $TmpDir 'm26.out') (Join-Path $TmpDir 'm26.err')
$ecA = $ec
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','1,','--steps','1','-q') (Join-Path $TmpDir 'm26b.out') (Join-Path $TmpDir 'm26b.err')
Check ($ecA -eq 2 -and $ec -eq 2) "M26 descending or malformed -j range exits 2 (got $ecA/$ec)"

# M27-M28: a short -j spec repeats its last entry for the remaining formats.
$m27 = Join-Path $TmpDir 'm27.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32,f16','-j','4','--steps','1','-q','--json') $m27 (Join-Path $TmpDir 'm27.err')
$m27t = if (Test-Path $m27) { Get-Content $m27 -Raw } else { '' }
$m27w = ''
if ($m27t) { try { $m27w = ((($m27t | ConvertFrom-Json).workers) -join ',') } catch { $m27w = 'parse-error' } }
Check ($ec -eq 0 -and $m27w -eq '4,4') "M27 -j 4 applies to every format (workers=$m27w)"
$m28 = Join-Path $TmpDir 'm28.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32,f16,f64,fp128,bf16','-j','1-4','--steps','1','-q','--json') $m28 (Join-Path $TmpDir 'm28.err')
$m28t = if (Test-Path $m28) { Get-Content $m28 -Raw } else { '' }
$m28w = ''
if ($m28t) { try { $m28w = ((($m28t | ConvertFrom-Json).workers) -join ',') } catch { $m28w = 'parse-error' } }
Check ($ec -eq 0 -and $m28w -eq '1,2,3,4,4') "M28 -j 1-4 carries its last entry to the remaining formats (workers=$m28w)"

# M29-M36: process priority flag (six levels, aliases, red warnings, guards).
$esc = [char]27
$m29ok = $true
foreach ($lv in @('low','below-normal','normal','above-normal','high','realtime')) {
    $m29 = Join-Path $TmpDir 'm29.out'
    $ec = Invoke-Cli @('0','-m','f32','--priority',$lv,'--steps','1','-q','--json') $m29 (Join-Path $TmpDir 'm29.err')
    $m29t = if (Test-Path $m29) { Get-Content $m29 -Raw } else { '' }
    $m29j = $null
    if ($m29t) { try { $m29j = $m29t | ConvertFrom-Json } catch { $m29j = $null } }
    if ($ec -ne 0 -or -not $m29j -or $m29j.steps -ne 1) { $m29ok = $false }
}
Check $m29ok "M29 all six --priority levels accepted in single-format JSON"
$m30ok = $true
foreach ($pair in @(@('--prio','low'), @('--process-priority','above_normal'), @('--priority','HIGH'))) {
    $m30 = Join-Path $TmpDir 'm30.out'
    $ec = Invoke-Cli @('0','-m','f32',$pair[0],$pair[1],'--steps','1','-q','--json') $m30 (Join-Path $TmpDir 'm30.err')
    if ($ec -ne 0) { $m30ok = $false }
}
Check $m30ok "M30 --prio/--process-priority aliases and case-insensitive level accepted"
$hadPSStyle = $null -ne (Get-Variable PSStyle -ErrorAction SilentlyContinue)
if ($hadPSStyle) { $oldRender = $PSStyle.OutputRendering; $PSStyle.OutputRendering = 'Ansi' }
$m31 = Join-Path $TmpDir 'm31.out'
$m31e = Join-Path $TmpDir 'm31.err'
$ec = Invoke-Cli @('0','-m','f32','--priority','high','--steps','1','-q','--json') $m31 $m31e
$m31raw = if (Test-Path $m31e) { [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($m31e)) } else { '' }
$m31j = if (Test-Path $m31) { try { (Get-Content $m31 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m31j -and $m31j.steps -eq 1 -and $m31raw.Contains("$esc[31m") -and $m31raw.Contains('[!!!]') -and $m31raw.Contains('不稳定')) "M31 --priority high warns in red on stderr and keeps stdout pure JSON"
$m32 = Join-Path $TmpDir 'm32.out'
$m32e = Join-Path $TmpDir 'm32.err'
$ec = Invoke-Cli @('0','-m','f32','--priority','realtime','--steps','1','-q','--json') $m32 $m32e
$m32raw = if (Test-Path $m32e) { [Text.Encoding]::UTF8.GetString([IO.File]::ReadAllBytes($m32e)) } else { '' }
Check ($ec -eq 0 -and $m32raw.Contains("$esc[31m") -and $m32raw.Contains('realtime') -and $m32raw.Contains('无响应')) "M32 --priority realtime warns in red about system unresponsiveness"
if ($hadPSStyle) { $PSStyle.OutputRendering = $oldRender }
$m33 = Join-Path $TmpDir 'm33.out'
$ec = Invoke-Cli @('0','-m','f32','--priority','turbo') $m33 (Join-Path $TmpDir 'm33.err')
$m33out = if (Test-Path $m33) { (Get-Item $m33).Length } else { -1 }
Check ($ec -eq 2 -and $m33out -eq 0) "M33 invalid --priority exits 2 with empty stdout (ec=$ec bytes=$m33out)"
$m34 = Join-Path $TmpDir 'm34.out'
$ec = Invoke-Cli @('0','-m','f32','--priority') $m34 (Join-Path $TmpDir 'm34.err')
$m34out = if (Test-Path $m34) { (Get-Item $m34).Length } else { -1 }
Check ($ec -eq 2 -and $m34out -eq 0) "M34 missing --priority value exits 2 with empty stdout (ec=$ec bytes=$m34out)"
$m35 = Join-Path $TmpDir 'm35.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','--priority','low','--steps','1','-q','--json','-y') $m35 (Join-Path $TmpDir 'm35.err')
$m35j = if (Test-Path $m35) { try { (Get-Content $m35 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m35j -and @($m35j.formats).Count -eq 1) "M35 --priority works together with -m all (ec=$ec)"
$m36 = Join-Path $TmpDir 'm36.out'
$m36e = Join-Path $TmpDir 'm36.err'
$ec = Invoke-Cli @('--pairwise','dec32,dpd32','--priority','low','--json') $m36 $m36e
$m36j = if (Test-Path $m36) { try { (Get-Content $m36 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m36j -and $m36j.mode -eq 'pairwise' -and $m36j.match -eq $true) "M36 --priority accepted on pairwise path (ec=$ec)"
$m37 = Join-Path $TmpDir 'm37.out'
$ec = Invoke-Cli @('0','-m','all','--only','','--steps','1','-q') $m37 (Join-Path $TmpDir 'm37.err')
$m37out = if (Test-Path $m37) { (Get-Item $m37).Length } else { -1 }
Check ($ec -eq 2 -and $m37out -eq 0) "M37 empty --only exits 2 with empty stdout (ec=$ec bytes=$m37out)"
$m38 = Join-Path $TmpDir 'm38.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32,f32','-j','1','--steps','1','-q','--json','-y') $m38 (Join-Path $TmpDir 'm38.err')
$m38j = if (Test-Path $m38) { try { (Get-Content $m38 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m38j -and @($m38j.formats).Count -eq 1 -and $m38j.total_steps -eq 1) "M38 duplicate --only entries are deduplicated (ec=$ec)"
$m39 = Join-Path $TmpDir 'm39.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32,','--steps','1','-q') $m39 (Join-Path $TmpDir 'm39.err')
$m39out = if (Test-Path $m39) { (Get-Item $m39).Length } else { -1 }
Check ($ec -eq 2 -and $m39out -eq 0) "M39 trailing comma in --only exits 2 with empty stdout (ec=$ec bytes=$m39out)"
$m40 = Join-Path $TmpDir 'm40.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','','--steps','1','-q') $m40 (Join-Path $TmpDir 'm40.err')
$m40out = if (Test-Path $m40) { (Get-Item $m40).Length } else { -1 }
Check ($ec -eq 2 -and $m40out -eq 0) "M40 empty -j spec exits 2 with empty stdout (ec=$ec bytes=$m40out)"
$m41 = Join-Path $TmpDir 'm41.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','-1','--steps','1','-q') $m41 (Join-Path $TmpDir 'm41.err')
$m41out = if (Test-Path $m41) { (Get-Item $m41).Length } else { -1 }
Check ($ec -eq 2 -and $m41out -eq 0) "M41 negative -j count exits 2 with empty stdout (ec=$ec bytes=$m41out)"
$m42 = Join-Path $TmpDir 'm42.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','1,bad','--steps','1','-q') $m42 (Join-Path $TmpDir 'm42.err')
$m42out = if (Test-Path $m42) { (Get-Item $m42).Length } else { -1 }
Check ($ec -eq 2 -and $m42out -eq 0) "M42 invalid -j tail after the chain cap exits 2 (ec=$ec bytes=$m42out)"
$m43 = Join-Path $TmpDir 'm43.out'
$ec = Invoke-Cli @('0','-m','f32','--pin','-1','--steps','1','-q') $m43 (Join-Path $TmpDir 'm43.err')
$m43out = if (Test-Path $m43) { (Get-Item $m43).Length } else { -1 }
Check ($ec -eq 2 -and $m43out -eq 0) "M43 negative --pin exits 2 instead of disabling pinning (ec=$ec bytes=$m43out)"
$m44 = Join-Path $TmpDir 'm44.out'
$ec = Invoke-Cli @('0','-m','f32','--pin','99999999999999999999','--steps','1','-q') $m44 (Join-Path $TmpDir 'm44.err')
$m44out = if (Test-Path $m44) { (Get-Item $m44).Length } else { -1 }
Check ($ec -eq 2 -and $m44out -eq 0) "M44 overflowing --pin exits 2 (ec=$ec bytes=$m44out)"
$m45 = Join-Path $TmpDir 'm45.out'
$ec = Invoke-Cli @('0','-m','f32','--sample-window','-1','--steps','1','-q') $m45 (Join-Path $TmpDir 'm45.err')
$m45out = if (Test-Path $m45) { (Get-Item $m45).Length } else { -1 }
Check ($ec -eq 2 -and $m45out -eq 0) "M45 negative --sample-window exits 2 instead of clamping (ec=$ec bytes=$m45out)"
# M46-M52: default -j ALL, `-j all`, inter-task process sleep bounds, per-thread summary.
$hw = [Environment]::ProcessorCount
$m46 = Join-Path $TmpDir 'm46.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','--steps','1','-q','--json','-y') $m46 (Join-Path $TmpDir 'm46.err')
$m46j = if (Test-Path $m46) { try { (Get-Content $m46 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m46j -and @($m46j.workers).Count -eq 1 -and $m46j.workers[0] -eq $hw -and $m46j.total_steps -eq $hw) "M46 omitted -j defaults to ALL logical cores (workers=$($m46j.workers[0]) hw=$hw)"
$m47 = Join-Path $TmpDir 'm47.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','all','--steps','1','-q','--json','-y') $m47 (Join-Path $TmpDir 'm47.err')
$m47j = if (Test-Path $m47) { try { (Get-Content $m47 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m47j -and $m47j.workers[0] -eq $hw) "M47 -j all resolves to all logical cores (workers=$($m47j.workers[0]))"
$m48 = Join-Path $TmpDir 'm48.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','1','--sleep','1','--steps','1','-q','--json','-y') $m48 (Join-Path $TmpDir 'm48.err')
$m48j = if (Test-Path $m48) { try { (Get-Content $m48 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m48j -and $m48j.process_sleep_ms -eq 10) "M48 --sleep clamps low values to 10 ms (got $($m48j.process_sleep_ms))"
$m49 = Join-Path $TmpDir 'm49.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','1','--sleep-ms','99999','--steps','1','-q','--json','-y') $m49 (Join-Path $TmpDir 'm49.err')
$m49j = if (Test-Path $m49) { try { (Get-Content $m49 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m49j -and $m49j.process_sleep_ms -eq 1000) "M49 --sleep-ms clamps high values to 1000 ms (got $($m49j.process_sleep_ms))"
$m50 = Join-Path $TmpDir 'm50.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','2','--sleep','system','--steps','1','-q','--json','-y') $m50 (Join-Path $TmpDir 'm50.err')
$m50j = if (Test-Path $m50) { try { (Get-Content $m50 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m50j -and $m50j.process_sleep_ms -eq 0) "M50 --sleep system is the default (got $($m50j.process_sleep_ms))"
$m51 = Join-Path $TmpDir 'm51.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32,f16','-j','2','--steps','2','--thread-summary','-q','--json','-y') $m51 (Join-Path $TmpDir 'm51.err')
$m51j = if (Test-Path $m51) { try { (Get-Content $m51 -Raw) | ConvertFrom-Json } catch { $null } } else { $null }
Check ($ec -eq 0 -and $m51j -and @($m51j.threads).Count -ge 1 -and $m51j.pool_threads -eq @($m51j.threads).Count) "M51 --thread-summary emits per-thread rows in JSON (threads=$(@($m51j.threads).Count))"
$m52 = Join-Path $TmpDir 'm52.out'
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','2','--steps','2','--thread-summary','-y') $m52 (Join-Path $TmpDir 'm52.err')
$m52t = if (Test-Path $m52) { Get-Content $m52 -Raw } else { '' }
Check ($ec -eq 0 -and $m52t.Contains('每线程总汇') -and $m52t.Contains('末格式')) "M52 --thread-summary prints the human per-thread table"
$ec = Invoke-Cli @('0','-m','f32','--sleep','10','--steps','1','-q') (Join-Path $TmpDir 'm53.out') (Join-Path $TmpDir 'm53.err')
Check ($ec -eq 2) "M53 --sleep is rejected outside -m all (ec=$ec)"
$ec = Invoke-Cli @('0','-m','all','--only','f32','-j','all,bad','--steps','1','-q') (Join-Path $TmpDir 'm54.out') (Join-Path $TmpDir 'm54.err')
Check ($ec -eq 2) "M54 -j all with a malformed tail exits 2 (ec=$ec)"

Write-Host ("CONTRACT_CHECKS={0} TOTAL_FAILS={1}" -f $checks, $fails.Count)
if ($fails.Count -ne 0) { $fails | ForEach-Object { Write-Host "FAIL $_" }; exit 1 }
exit 0
