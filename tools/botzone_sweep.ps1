# SPDX-License-Identifier: GPL-2.0-or-later
# Unattended Offline Botzone runs for shader recording (issue #21): no controller input and no window
# focus. The game's own menu pages start the match (GOW3_BOTZONE_AUTO, src/runtime_owl_menu.c): the main
# menu opens Botzone after 20 s, the Botzone page turns on one map tile and starts, the spawn page
# readies the player. Run it against a TEST COPY of the port, never a player's or Jan's own folder:
#
#   .\tools\botzone_sweep.ps1 -GameDir E:\Games\KZSF-build\owl-test-14texcover -Tiles 1,2,3 -Minutes 4
#
# For every tile in -Tiles (the map's place in the Botzone map grid, 1 = top left, row by row):
#   1. restores the copy's saves to their state at the start (and at the end, whatever happens);
#   2. sets display_mode=windowed in the copy's user\settings.ini (restored at the end);
#   3. starts the game (--play) with GOW3_BOTZONE_AUTO=<tile>, GOW3_BOTZONE_BOTS and GOW3_GUM_TRACE=1;
#   4. follows game.log: the Botzone page opened, the map that loaded (levels.multi_player.<name>), the spawn
#      page opened; then stays -Minutes on the map (bots fight; a killed player respawns by the game's own
#      timer and the spawn page's);
#   5. copies game.log, counts the shader keys the cache gained from the spawn on (the warm-up top-up of a
#      newer list is counted apart), notes an inactivity kick (warzone/inactivity.gum), stops the game, and
#      writes the tile -> map line to tiles.tsv (the grid order is read from the log, never assumed).
# The texture pack is off for these runs (GOW3_TEXTURE_PACK=0; -TexturePack keeps it).
# At the end scripts\shader_cache_export.py writes what the copy's cache gained to recorded.gz; merge it
# with scripts\shader_list_import.py as in docs\shader-coverage.md.
#
# The game window still opens on the screen (the screen lock applies), but nothing is pressed.
# Nothing here is pushed or uploaded. Needs Windows PowerShell 5.1 and Python (for the export).
param(
    [Parameter(Mandatory)][string]$GameDir,
    [int[]]$Tiles = @(1, 2, 3, 4, 5, 6, 7, 8, 9, 10),
    [double]$Minutes = 4,
    [int]$Bots = 11,
    [int]$StartTimeout = 600,
    [string]$Out = '',
    [string]$Python = 'C:\Users\buser\AppData\Local\Programs\Python\Python311\python.exe',
    [int]$Retries = 1,
    [switch]$TexturePack,   # keep the copy's texture pack on (default: off, GOW3_TEXTURE_PACK=0, as the mp_06 proof run)
    [switch]$KeepRunning
)
$ErrorActionPreference = 'Stop'
$repo = Split-Path -Parent $PSScriptRoot
$GameDir = (Resolve-Path $GameDir).Path.TrimEnd('\')
foreach ($forbidden in 'E:\Games\Killzone Shadow Fall OWL', 'E:\Games\Killzone Shadow Fall PC', 'E:\Games\Killzone Shadow Fall') {
    if ($GameDir -ieq $forbidden) { throw "$GameDir is not a test copy: refusing to run." }
}
if (-not (Test-Path "$GameDir\user\settings.ini") -or -not (Test-Path "$GameDir\Killzone Shadow Fall OWL.exe")) {
    throw "$GameDir does not look like a port folder (no user\settings.ini or launcher exe)."
}
foreach ($tile in $Tiles) { if ($tile -lt 1 -or $tile -gt 32) { throw "Tile ${tile}: tiles are 1-32." } }
if ($Bots -lt 1 -or $Bots -gt 11) { throw "Bots: 1-11." }
if (-not $Out) { $Out = Join-Path $GameDir ('botzone-' + (Get-Date -Format 'yyyyMMdd-HHmmss')) }
New-Item -ItemType Directory -Force $Out | Out-Null

$save = "$GameDir\user\ps4\savedata"
$ini = "$GameDir\user\settings.ini"
$cache = "$GameDir\user\ps4\cache\CUSA00190"
$summary = Join-Path $Out 'summary.txt'
$tilesFile = Join-Path $Out 'tiles.tsv'

function Say($text) { $line = '{0:HH:mm:ss} {1}' -f (Get-Date), $text; Write-Host $line; Add-Content $summary $line }
function Game-Processes { Get-Process -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$GameDir\") } }
function Stop-Game { Game-Processes | Stop-Process -Force -ErrorAction SilentlyContinue; Start-Sleep 3 }
function Newest-Log { $d = Get-ChildItem "$GameDir\user\logs" -Directory -ErrorAction SilentlyContinue | Sort-Object LastWriteTime -Descending | Select-Object -First 1; if ($d) { $d.FullName } }
# The first match of $pattern in game.log (a MatchInfo), waiting at most $timeout s; $null when the game
# ended or the time ran out.
function Wait-Log($log, $pattern, $timeout) {
    for ($i = 0; $i -lt $timeout; $i++) {
        if ((Test-Path "$log\game.log")) {
            $m = Select-String -Path "$log\game.log" -Pattern $pattern | Select-Object -First 1
            if ($m) { return $m }
        }
        if (-not (Game-Processes)) { return $null }
        Start-Sleep 1
    }
    return $null
}
function Cache-Count { if (Test-Path $cache) { @(Get-ChildItem $cache -Filter *.key -ErrorAction SilentlyContinue).Count } else { 0 } }

$backup = Join-Path $Out 'savedata-before'
Remove-Item $backup -Recurse -Force -ErrorAction SilentlyContinue
if (Test-Path $save) { Copy-Item $save $backup -Recurse -Force }
$iniBackup = Join-Path $Out 'settings.ini.before'
Copy-Item $ini $iniBackup -Force
Say "output $Out; saves backed up to $backup"
if (-not (Test-Path $tilesFile)) { "tile`tmap`tnew_keys_in_play`tkeys_before_spawn`tminutes`tresult" | Set-Content -Encoding ascii $tilesFile }
Stop-Game
$lines = [string[]](Get-Content $ini)
foreach ($kv in @('display_mode=windowed')) {
    $key = $kv.Split('=')[0]
    if ($lines -match "^$key=") { $lines = $lines -replace "^$key=.*", $kv } else { $lines += $kv }
}
$lines | Set-Content -Encoding ascii $ini
$keysAtStart = Cache-Count
try {
    foreach ($tile in $Tiles) {
      for ($attempt = 0; $attempt -le $Retries; $attempt++) {
        $tag = "tile$tile"
        Say ("== $tag" + $(if ($attempt) { " (attempt $($attempt + 1))" }))
        Stop-Game
        if (Test-Path $save) { Remove-Item $save -Recurse -Force }
        if (Test-Path $backup) { Copy-Item $backup $save -Recurse -Force }
        $env:GOW3_BOTZONE_AUTO = "$tile"
        $env:GOW3_BOTZONE_BOTS = "$Bots"
        $env:GOW3_GUM_TRACE = '1'
        $env:GOW3_FPS_LOG = '1'
        if ($TexturePack) { Remove-Item Env:GOW3_TEXTURE_PACK -ErrorAction SilentlyContinue } else { $env:GOW3_TEXTURE_PACK = '0' }
        $before = Newest-Log
        $keysBefore = Cache-Count
        Start-Process -FilePath "$GameDir\Killzone Shadow Fall OWL.exe" -ArgumentList '--play' -WorkingDirectory $GameDir
        $log = $null
        for ($i = 0; $i -lt 90 -and -not $log; $i++) { Start-Sleep 1; $n = Newest-Log; if ($n -and $n -ne $before) { $log = $n } }
        if (-not $log) { Say "$tag : no game log appeared"; continue }
        $result = 'ok'
        $map = ''
        $keysAtSpawn = $null
        if (-not (Wait-Log $log 'Botzone auto: on' 120)) { $result = 'the game did not take GOW3_BOTZONE_AUTO (an older build?)' }
        elseif (-not (Wait-Log $log 'game opened warzone/botzone\.gum' $StartTimeout)) { $result = 'the Botzone page never opened (main menu timer)' }
        else {
            $level = Wait-Log $log 'Botzone auto: map levels\.multi_player\.([a-z0-9_]+)' 240
            if ($level) { $map = $level.Matches[0].Groups[1].Value } else { $result = 'no multiplayer map loaded (Botzone page timer or Create())' }
            if ($level -and -not (Wait-Log $log 'game opened warzone/spawnselect\.gum' 180)) { $result = 'the spawn page never opened' }
            elseif ($level) { $keysAtSpawn = Cache-Count }
        }
        Say "$tag : $result$(if ($map) { "; map $map" })"
        $alive = $false
        if ($result -eq 'ok') {
            $end = (Get-Date).AddMinutes($Minutes)
            while ((Get-Date) -lt $end -and (Game-Processes)) { Start-Sleep 5 }
            $alive = [bool](Game-Processes)
            if (-not $alive) { $result = 'the game ended during play' }
        }
        Copy-Item "$log\game.log" "$Out\$tag.game.log" -Force -ErrorAction SilentlyContinue
        if (Test-Path "$log\errors.log") { Copy-Item "$log\errors.log" "$Out\$tag.errors.log" -Force }
        $waits = (Select-String -Path "$log\game.log" -Pattern '^Shaders: .*waits for a compile' -ErrorAction SilentlyContinue | Select-Object -Last 1)
        # The game reads each page twice (two lookups), so two lines are one page.
        $spawns = [int][Math]::Ceiling(@(Select-String -Path "$log\game.log" -Pattern 'game opened warzone/spawnselect\.gum' -ErrorAction SilentlyContinue).Count / 2)
        $deaths = [int][Math]::Ceiling(@(Select-String -Path "$log\game.log" -Pattern 'game opened warzone/playerkilled\.gum' -ErrorAction SilentlyContinue).Count / 2)
        if (Select-String -Path "$log\game.log" -Pattern 'game opened warzone/inactivity\.gum' -Quiet -ErrorAction SilentlyContinue) { $result = 'kicked for inactivity'; $alive = $false }
        $keysNow = Cache-Count
        $beforeSpawn = $(if ($null -ne $keysAtSpawn) { $keysAtSpawn - $keysBefore } else { $keysNow - $keysBefore })
        $newKeys = $(if ($null -ne $keysAtSpawn) { $keysNow - $keysAtSpawn } else { 0 })
        Say ("$tag : alive at the end: $alive; spawns: $spawns; deaths: $deaths; new shader keys in play: $newKeys (before the spawn, warm-up and menus: $beforeSpawn); {0}" -f
             $(if ($waits) { $waits.Line.Substring(0, [Math]::Min(150, $waits.Line.Length)) } else { 'no shader line' }))
        if (-not $KeepRunning) { Stop-Game }
        "$tile`t$map`t$newKeys`t$beforeSpawn`t$Minutes`t$result" | Add-Content -Encoding ascii $tilesFile
        if ($alive -or $result -eq 'kicked for inactivity') { break }  # a kick would happen again
      }
    }
}
finally {
    Stop-Game
    Remove-Item Env:GOW3_BOTZONE_AUTO, Env:GOW3_BOTZONE_BOTS, Env:GOW3_GUM_TRACE, Env:GOW3_TEXTURE_PACK -ErrorAction SilentlyContinue
    if (Test-Path $save) { Remove-Item $save -Recurse -Force }
    if (Test-Path $backup) { Copy-Item $backup $save -Recurse -Force }
    Copy-Item $iniBackup $ini -Force
    Say 'saves and settings.ini put back'
}
Say ("shader keys in the cache: {0} -> {1}" -f $keysAtStart, (Cache-Count))
& $Python -I "$repo\scripts\shader_cache_export.py" $cache --out "$Out\recorded.gz" | ForEach-Object { Say $_ }
