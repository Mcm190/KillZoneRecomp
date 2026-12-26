# SPDX-License-Identifier: GPL-2.0-or-later
# Scripted fighting for shader coverage runs (dot-sourced by tools\shader_coverage.ps1 and
# tools\botzone_sweep.ps1): a fixed loop of GOW3_PAD_FILE tokens (see src/runtime_pad.c) that fires,
# aims, turns, moves, throws grenades, swaps weapons, reloads, sends the OWL, melees and jumps, so the
# weapon, muzzle, impact, explosion, ECHO/OWL and enemy-reaction shaders get compiled and recorded.
# Each step is (tokens, milliseconds held). Weapon swap is a 0.12 s Triangle tap: a 0.4 s press never
# switches (owl-tools/research/WEAPON-CLASSES-14.md, give check 3). Never Options or the touchpad
# (pause menu, photo mode).
$script:CombatSteps = @(
    @('r2', 1200), @('l2 r2', 1200), @('rx=40 r2', 700), @('rx=215 r2', 700), @('ly=0 r2', 1000),
    @('lx=0 r2', 600), @('lx=255 r2', 600), @('', 300), @('r1', 120), @('', 1500),
    @('triangle', 120), @('', 700), @('r2', 900), @('ry=90 r2', 500), @('ry=170 r2', 500),
    @('square', 120), @('', 1200), @('l1', 120), @('', 800), @('up', 120), @('', 500),
    @('r3', 120), @('', 500), @('cross', 120), @('', 400), @('ly=255 r2', 800), @('', 300)
)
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
    while ((Get-Date) -lt $end) {
        foreach ($step in $script:CombatSteps) {
            if ((Get-Date) -ge $end) { break }
            if ($Alive -and -not (& $Alive)) { [IO.File]::WriteAllText($PadFile, ''); return $steps }
            if ($Focus -and ($steps % 9) -eq 0) { & $Focus | Out-Null }
            $text = Get-CombatText $step[0] $last
            [IO.File]::WriteAllText($PadFile, $text)
            $last = $text.Length
            # A step that is not (tokens, ms) would stop the whole run (C1a, 26 Dec 2026: a null
            # -Milliseconds ended a chapter run in its fight): hold it 300 ms and say so instead.
            $ms = 300
            if ($step -is [array] -and $step.Count -ge 2 -and $null -ne $step[1]) { $ms = [int]$step[1] }
            else { Write-Warning "combat step $steps is not (tokens, ms): '$step'" }
            Start-Sleep -Milliseconds $ms
            $steps++
        }
    }
    $text = Get-CombatText '' $last
    [IO.File]::WriteAllText($PadFile, $text)
    return $steps
}
