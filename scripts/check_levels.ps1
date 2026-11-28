# A_or_B level table connectivity check (read-only)
# SPDX-License-Identifier: GPL-3.0
#
# Usage:
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\check_levels.ps1
#   scripts\check_levels.bat        (same thing, double-clickable)
#
# Parses kScenes[] and every kXxxChoices[] out of src\aorb_core.cpp and reports:
#   - total / playable / ending counts
#   - dead links (Choice::target that has no matching scene id)
#   - non-ending scenes with no outgoing choice
#   - scenes nobody can reach
#   - longest non-repeating route, and which endings are reachable from kEntryId
#
# It does NOT compile, run, or modify anything. Adding a level needs no change
# here: scene id -> choices array is read straight from the kScenes[] row.

$ErrorActionPreference = 'Stop'

$root = Split-Path -Parent $PSScriptRoot
$src  = Join-Path $root 'src\aorb_core.cpp'
if (-not (Test-Path -LiteralPath $src)) {
    Write-Host "not found: $src"
    exit 2
}

$t = [System.IO.File]::ReadAllText($src, [System.Text.Encoding]::UTF8)

# ---------- entry id ----------
$entry = 'elev_1'
$mEntry = [regex]::Match($t, 'kEntryId\s*=\s*"([a-z0-9_]+)"')
if ($mEntry.Success) { $entry = $mEntry.Groups[1].Value }

# ---------- 1. scenes: id, type, level, fakeLevel, title, choices-array ----------
$map = [ordered]@{}
$sceneRx = '(?m)^\s*\{\s*"([a-z0-9_]+)",\s*([1-4]),\s*(-?\d+),\s*(\d+),\s*(?:nullptr|"[^"]*"),\s*"([^"]*)",\s*[A-Za-z0-9_]+,\s*[^,]+,\s*(?:([A-Za-z0-9_]+)|nullptr)\s*,'
foreach ($m in [regex]::Matches($t, $sceneRx)) {
    $real = [int]$m.Groups[3].Value
    $fake = [int]$m.Groups[4].Value
    $shown = $real
    if ($fake -ne 0) { $shown = $fake }
    $map[$m.Groups[1].Value] = [pscustomobject]@{
        Type     = [int]$m.Groups[2].Value
        Shown    = $shown
        Title    = $m.Groups[5].Value
        ChoiceSym= $m.Groups[6].Value
    }
}
if ($map.Count -eq 0) { Write-Host 'kScenes not parsed'; exit 2 }
if (-not $map.Contains($entry)) { Write-Host "entry '$entry' not in kScenes"; exit 1 }

# ---------- 2. choices arrays: symbol -> targets ----------
$bySym = @{}
$choiceRx = '(?ms)^\s*static const Choice (k[A-Za-z0-9_]+Choices)\[\] = \{(.*?)\n\};'
foreach ($c in [regex]::Matches($t, $choiceRx)) {
    $targets = @()
    foreach ($tt in [regex]::Matches($c.Groups[2].Value, '"([A-D])",\s*"[^"]*",\s*"([a-z0-9_]+)"')) {
        $targets += [pscustomobject]@{ Key = $tt.Groups[1].Value; Target = $tt.Groups[2].Value }
    }
    $bySym[$c.Groups[1].Value] = $targets
}

$edges = @{}
$missingSym = @()
foreach ($k in $map.Keys) {
    $sym = $map[$k].ChoiceSym
    if ($map[$k].Type -eq 4) { continue }          # ending: no choices by design
    if ([string]::IsNullOrEmpty($sym) -or $sym -eq 'nullptr') { continue }  # caught by step 4
    if (-not $bySym.ContainsKey($sym)) { $missingSym += "$k -> $sym"; continue }
    $edges[$k] = @($bySym[$sym] | ForEach-Object { $_.Target })
}

# ---------- 3. dead links ----------
$dead = @()
foreach ($k in $edges.Keys) {
    foreach ($n in $edges[$k]) {
        if (-not $map.Contains($n)) { $dead += "$k -> $n" }
    }
}

# ---------- 4. non-ending scenes with no outgoing choice ----------
$dangling = @()
foreach ($k in $map.Keys) {
    if ($map[$k].Type -eq 4) { continue }
    if (-not $edges.Contains($k)) { $dangling += $k }
}

# ---------- 5. scenes nobody points to ----------
$unreach = @()
foreach ($k in $map.Keys) {
    if ($k -eq $entry) { continue }
    $in = $false
    foreach ($e in $edges.Keys) { if ($edges[$e] -contains $k) { $in = $true; break } }
    if (-not $in) { $unreach += $k }
}

# ---------- 6. DFS: longest route + reachable endings ----------
$script:max = 0
$script:best = @()
$script:reach = @{}
function Walk($id, $path) {
    if ($map[$id].Type -eq 4) {
        $script:reach[$id] = $true
        if ($path.Count -gt $script:max) { $script:max = $path.Count; $script:best = $path }
        return
    }
    if (-not $edges.Contains($id)) { return }
    foreach ($n in $edges[$id]) {
        if ((-not $path.Contains($n)) -and $map.Contains($n)) { Walk $n ($path + $n) }
    }
}
Walk $entry @($entry)

# ---------- 7. report ----------
$endings  = @($map.Keys | Where-Object { $map[$_].Type -eq 4 })
$playable = @($map.Keys | Where-Object { $map[$_].Type -ne 4 })

Write-Host "entry    : $entry"
Write-Host "scenes   : total=$($map.Count) playable=$($playable.Count) endings=$($endings.Count)"
Write-Host "longest  : $script:max scenes"
Write-Host "route    : $($script:best -join ' -> ')"
Write-Host "endings  : reachable=$($script:reach.Count)/$($endings.Count)  $(($script:reach.Keys | Sort-Object) -join ', ')"

$fail = $false
if ($missingSym.Count) { Write-Host "MISSING ARRAY : $($missingSym -join ', ')"; $fail = $true }
if ($dead.Count)    { Write-Host "DEAD LINK     : $($dead -join ', ')";      $fail = $true }
else                { Write-Host 'dead links    : none' }
if ($dangling.Count){ Write-Host "NO OUTGOING   : $($dangling -join ', ')";  $fail = $true }
else                { Write-Host 'no-exit       : none' }
if ($unreach.Count) { Write-Host "UNREACHABLE   : $($unreach -join ', ')";   $fail = $true }
else                { Write-Host 'unreachable   : none' }
$orphan = @($endings | Where-Object { -not $script:reach.Contains($_) })
if ($orphan.Count) { Write-Host "UNSEEN ENDING : $($orphan -join ', ')" }

if ($fail) {
    Write-Host "`nFAILED"
    exit 1
}
Write-Host "`nOK"
exit 0
