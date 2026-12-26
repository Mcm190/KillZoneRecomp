# SPDX-License-Identifier: GPL-2.0-or-later
# Scripted fighting for shader coverage runs (dot-sourced by tools\shader_coverage.ps1 and
# tools\botzone_sweep.ps1): a fixed loop of GOW3_PAD_FILE tokens (see src/runtime_pad.c) that fires,
# aims, turns, moves, throws grenades, swaps weapons, reloads, sends the OWL, melees and jumps, so the
# weapon, muzzle, impact, explosion, ECHO/OWL and enemy-reaction shaders get compiled and recorded.
# Each step is (tokens, milliseconds held). Weapon swap is a 0.12 s Triangle tap: a 0.4 s press never
# switches (owl-tools/research/WEAPON-CLASSES-14.md, give check 3). Never Options or the touchpad
# (pause menu, photo mode). Two quiet steps of 2.6 s per loop: the game gives the next -Give gun only two
# seconds after the player's last shot (src/runtime_give_weapon.c), and a loop that always fires gave 3 of
# 40 guns in 5 minutes (coverage 2, 26 Dec 2026).
# The name is long on purpose: PowerShell names ignore case, and a caller's own $combatSteps counter
# (shader_coverage.ps1 had one, 26 Dec 2026) overwrote this table, so the fight sent nothing.
$script:OwlCombatPadSteps = @(
    @('r2', 1200), @('l2 r2', 1200), @('rx=40 r2', 700), @('rx=215 r2', 700), @('ly=0 r2', 1000),
    @('lx=0 r2', 600), @('lx=255 r2', 600), @('', 300), @('r1', 120), @('', 1500),
    @('triangle', 120), @('', 700), @('r2', 900), @('ry=90 r2', 500), @('ry=170 r2', 500),
    @('square', 120), @('', 2600), @('l1', 120), @('', 800), @('up', 120), @('', 500),
    @('r3', 120), @('', 500), @('cross', 120), @('', 400), @('ly=255 r2', 800), @('', 2600)
)
# GOW3_GIVE_EVERY spreading the guns of -Give over $Seconds of fighting ("all" is the game's list of 40
# campaign guns, src/give_weapon.h); at least 3 s, the game's own floor.
function Get-GiveEvery([string]$Give, [double]$Seconds) {
    $guns = if ($Give -eq 'all') { 40 } else { @($Give.Split(',') | Where-Object { $_ }).Count }
    if ($guns -lt 1) { return 12 }
    return [int][Math]::Max(3, [Math]::Floor($Seconds / $guns))
}
# The pad file is re-read when its time or size changes; Windows file times are whole seconds here,
# so two writes in the same second must differ in size. Pads with spaces when the size would repeat.
function Get-CombatText([string]$tokens, [int]$previousLength) {
    $text = $tokens
    while ($text.Length -eq $previousLength) { $text += ' ' }
    return $text
}
# Plays the loop for $Seconds into $PadFile. $Focus (a scriptblock) brings the game window forward
# before each step (scripted input is ignored in the background); $Alive ends the loop when false.
# Returns the number of steps played.
function Invoke-CombatLoop([string]$PadFile, [double]$Seconds, [scriptblock]$Focus, [scriptblock]$Alive) {
    $end = (Get-Date).AddSeconds($Seconds)
    $steps = 0
    $last = -1
    $table = @($script:OwlCombatPadSteps)
    if ($table.Count -lt 2 -or @($table | Where-Object { -not ($_ -is [array] -and $_.Count -eq 2) }).Count) {
        throw 'combat_pad.ps1: the step table is not (tokens, ms) pairs (overwritten by the caller?)'
    }
    while ((Get-Date) -lt $end) {
        foreach ($step in $table) {
            if ((Get-Date) -ge $end) { break }
            if ($Alive -and -not (& $Alive)) { [IO.File]::WriteAllText($PadFile, ''); return $steps }
            if ($Focus -and ($steps % 9) -eq 0) { & $Focus | Out-Null }
            $text = Get-CombatText $step[0] $last
            [IO.File]::WriteAllText($PadFile, $text)
            $last = $text.Length
            Start-Sleep -Milliseconds ([int]$step[1])
            $steps++
        }
    }
    $text = Get-CombatText '' $last
    [IO.File]::WriteAllText($PadFile, $text)
    return $steps
}
