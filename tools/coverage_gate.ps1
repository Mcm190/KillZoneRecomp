# SPDX-FileCopyrightText: Copyright 2026 OWL fork
# SPDX-License-Identifier: GPL-2.0-or-later
<#
Shader coverage gate: what a player with an EMPTY cache and the shipped list still compiles while playing,
per campaign chapter and per Botzone map, as one table (tools\coverage_gate.py).

  tools\coverage_gate.ps1 -GameDir <test copy> [-Chapters 1:0,2:0,...] [-Tiles 1,2,...]
                          [-Maps mp_01,... -Grid <grid.tsv>] [-Fly tools\fly-routes\survey.route]
                          [-MapMinutes 2] [-Out <folder>]

The copy's warmup\ folder is the list under test (put the shipped one there first). For each chapter and map:
the cache is emptied (the copy's own cache folders are moved to user\ps4\cache\owl-gate-aside first and put
back at the end, whatever happens), then tools\shader_coverage.ps1 (chapter, flown with -Fly) or
tools\botzone_sweep.ps1 (one tile, -MapMinutes of passive play) runs it. Each run's folder keeps its
game.log and recorded.gz: exactly the pipelines the list did not have, ready for scripts\shader_list_import.py.
-Maps resolves map names through -Grid (botzone_sweep.ps1's grid.tsv); without DLC folders tile n = mp_n.
The NVIDIA/AMD driver's own shader cache outside the copy is not emptied, so compiles are faster than on a
new PC; the counts are not affected. Test copies only; nothing is pushed or uploaded. The game window opens
on the screen: hold the screen lock (SCREEN-LOCK.txt) while it runs.
#>
param(
    [Parameter(Mandatory)][string]$GameDir,
    [string[]]$Chapters = @(),
    [int[]]$Tiles = @(),
    [string[]]$Maps = @(),
    [string]$Grid = '',
    [string]$Fly = '',
    [int]$LoadSeconds = 100,
    [double]$MapMinutes = 2,
    [switch]$MenuShots,          # screenshots of each menu step of the chapter runs (to see a missed walk)
    [double]$StopAfterMinutes = 0,  # no new chapter or map after this many minutes (screen blocks)
    [string]$Out = '',
    [string]$Python = 'C:\Users\buser\AppData\Local\Programs\Python\Python311\python.exe'
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$GameDir = (Resolve-Path $GameDir).Path.TrimEnd('\')
if ($GameDir -notmatch '\\owl-test[^\\]*$') { throw "only test copies named owl-test*: $GameDir" }
$Chapters = @($Chapters | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
$Maps = @($Maps | ForEach-Object { $_ -split ',' } | Where-Object { $_ })
if ($Maps) {
    if (-not $Grid -or -not (Test-Path $Grid)) { throw '-Maps needs -Grid <grid.tsv> (tools\botzone_sweep.ps1 writes it).' }
    $byMap = @{}
    foreach ($row in (Get-Content $Grid | Select-Object -Skip 1)) { $t, $m = $row.Split("`t"); if ($m) { $byMap[$m] = [int]$t } }
    foreach ($m in $Maps) { if (-not $byMap.ContainsKey($m)) { throw "map $m is not in $Grid" }; $Tiles += $byMap[$m] }
}
if (-not $Chapters -and -not $Tiles) { throw 'nothing to run: give -Chapters, -Tiles or -Maps.' }
if (-not $Fly) { $Fly = "$repo\tools\fly-routes\survey.route" }
if (-not $Out) { $Out = "E:\Games\KZSF-build\owl-tools\gate-$(Get-Date -Format 'yyyyMMdd-HHmm')" }
New-Item -ItemType Directory -Force $Out | Out-Null
$cacheDir = "$GameDir\user\ps4\cache"
$aside = "$cacheDir\owl-gate-aside"
$names = @('CUSA00190', 'driver-CUSA00190')
function Say($m) { $l = "{0:HH:mm:ss} {1}" -f (Get-Date), $m; Write-Host $l; Add-Content "$Out\gate.log" $l }
function Key-Count($dir) { if (Test-Path $dir) { @(Get-ChildItem $dir -Filter *.key -ErrorAction SilentlyContinue).Count } else { 0 } }
# Removes only the caches the gate's own runs made: the copy's are in $aside by then.
function Clear-GateCache {
    if (-not (Test-Path $aside)) { throw 'the copy cache is not aside: refusing to delete a cache' }
    foreach ($n in $names) { if (Test-Path "$cacheDir\$n") { Remove-Item "$cacheDir\$n" -Recurse -Force } }
}

if (Test-Path $aside) { throw "$aside exists: a gate run did not put the copy's cache back. Move its folders back to $cacheDir first." }
$keysBefore = Key-Count "$cacheDir\CUSA00190"
New-Item -ItemType Directory -Force $aside | Out-Null
foreach ($n in $names) { if (Test-Path "$cacheDir\$n") { Move-Item "$cacheDir\$n" "$aside\$n" } }
Say "copy cache ($keysBefore keys) moved to $aside; list under test: $GameDir\warmup"
$folders = @()
$gateFrom = Get-Date
function Time-Up($what) {
    if ($StopAfterMinutes -gt 0 -and ((Get-Date) - $gateFrom).TotalMinutes -ge $StopAfterMinutes) {
        Say "time is up ($StopAfterMinutes min): $what and later not run"; return $true
    }
    return $false
}
$chapterMisses = 0
try {
    foreach ($c in $Chapters) {
        if (Time-Up "chapter $c") { break }
        if ($chapterMisses -ge 2) { Say "two chapters in a row never reached their level: chapter $c and later not run (menu walk)"; break }
        Clear-GateCache
        $o = "$Out\ch$($c.Replace(':', '-'))"
        Say "== chapter $c (empty cache) -> $o"
        # Its own PowerShell process, as owl-tools/lowmem14 runs it (3 of 3 menu walks reached the level there, 0 of 10
        # in-process on 2026-12-26: the campaign page check missed and the first cross started Continue).
        $argv = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', "$repo\tools\shader_coverage.ps1", '-GameDir', $GameDir, '-Chapters', $c,
                  '-LoadSeconds', "$LoadSeconds", '-Retries', '1', '-Out', $o)
        if ($Fly) { $argv += @('-Fly', $Fly) }
        if ($MenuShots) { $argv += '-MenuShots' }
        $argv = @($argv | ForEach-Object { if ($_ -match '\s') { '"' + $_ + '"' } else { $_ } })
        try {
            $p = Start-Process powershell -ArgumentList $argv -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Out\ch$($c.Replace(':', '-')).out" -RedirectStandardError "$Out\ch$($c.Replace(':', '-')).err"
            $p.WaitForExit()
        }
        catch { Say "chapter $c failed: $($_.Exception.Message)" }
        $folders += $o
        Say "chapter $c done: $((Get-Content "$o\summary.txt" -ErrorAction SilentlyContinue | Select-Object -Last 3) -join ' | ')"
        if (Select-String -Path "$o\summary.txt" -Pattern 'game alive at the end: True' -Quiet -ErrorAction SilentlyContinue) { $chapterMisses = 0 } else { $chapterMisses++ }
    }
    foreach ($t in $Tiles) {
        if (Time-Up "tile $t") { break }
        Clear-GateCache
        $o = "$Out\tile$t"
        Say "== tile $t (empty cache) -> $o"
        try { & "$repo\tools\botzone_sweep.ps1" -GameDir $GameDir -Tiles $t -Minutes $MapMinutes -Retries 1 -Out $o *>&1 | Out-File "$Out\tile$t.out" }
        catch { Say "tile $t failed: $($_.Exception.Message)" }
        $folders += $o
        Say "tile $t done: $((Get-Content "$o\summary.txt" -ErrorAction SilentlyContinue | Select-Object -Last 3) -join ' | ')"
    }
} finally {
    Clear-GateCache
    foreach ($n in $names) { if (Test-Path "$aside\$n") { Move-Item "$aside\$n" "$cacheDir\$n" } }
    if (-not @(Get-ChildItem $aside -Force)) { Remove-Item $aside -Force }
    $keysAfter = Key-Count "$cacheDir\CUSA00190"
    Say "copy cache put back: $keysAfter keys (before: $keysBefore)$(if ($keysAfter -ne $keysBefore) { ' - DIFFERENT, check by hand' })"
}
if ($folders) {
    & $Python -I "$repo\tools\coverage_gate.py" @folders --tsv "$Out\gate.tsv" | Tee-Object -FilePath "$Out\gate.txt"
}
