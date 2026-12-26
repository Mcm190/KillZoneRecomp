# DualSense adaptive triggers per weapon model (OWL 1.4, branch claude/14-ds5-triggers)

Adaptive triggers stay **off** until you turn them on, as before. This adds a third choice to
*Trigger feel*, **Per weapon model**. The style is set in the launcher (Controller > DualSense), in the
in-game menu (Controls > Vibration and triggers), or with `adaptive_trigger_style=model` in settings.ini.
With that style each gun can have its own feel, and `user\dualsense-triggers.ini` can change any of them
while you play.

## What the game gives us

| Source | What it has | Used for |
|---|---|---|
| The game's pad calls (PS4 SDK) | scePadInit/Open/ReadState/Read, **SetVibration**, **SetLightBar**/ResetLightBar, orientation calls. **No trigger call.** The PS4 SDK has none; only the PS5 SDK's scePadSetTriggerEffect has trigger effects. sceUserService only gives the user id. | Rumble: the game's two motors, scaled by Vibration %. Light bar: the game's colour, which is its health gauge (DUALSENSE-DEEP.md). |
| The game's weapon data (01.81) | AmmoEjectorResource: AmmoResource (+0x58, whose Name is the gun, e.g. `AmmoResource_VSA_LSR44_AR`), WeaponId String (+0x80), AmmoPerShot, FireChargeTime, FireRumbleResource. AmmoResource: RoundsPerMagazine, AmmoLowWarningAmount. Continuous/Discrete fields (RoundsPerSecond, MustReleaseTriggerToFire, BurstSize) exist, but where they sit in the inheritance is not proven. | The gun's class and model key (`src/pad_weapon.h`, `src/pad_trigger_table.h`), read at the player's shot (hook at 0xca5a20, read only). |
| OWL's DualSense layer | `SDL_SendGamepadEffect` with the DualSense output report (`src/pad_dualsense.h`). Per trigger: Off (0x05), Feedback (0x21: resistance from a position 0-9, strength 1-8), Weapon (0x25: a wall from zone 2-7 that gives way at zone 3-8, strength 1-8), Vibration (0x26: buzz past a position, amplitude 1-8, 1-255 Hz). Also the player lights. The multi-position modes and the debug modes 0xFC-0xFE are not used; the debug modes corrupt the pad's trigger state. | Everything below. |

So every trigger feel is an OWL addition. A PS4 game has no original trigger feel to copy.

## How a feel is chosen

1. On each player shot, `pad_weapon.h` gives the gun one of 9 classes (rifle, SMG, LMG, pistol, shotgun,
   sniper, launcher, beam, unknown). This is unchanged from 1.4.
2. The **model key** comes from the AmmoResource Name. It is lower case, and drops `AmmoResource_`, the
   faction (HGH, VSA, ISA, DLC) and the variant words (MP, High, Low, Normal, AI, SP, Mounted):

   | Key | Gun (01.81) |
   |---|---|
   | `lsr44_ar`, `sta47_ar`, `sta59b_ar`, `m82g_ar`, `m82_ar`, `m55_ar`, `sta14` | rifles |
   | `sta25_smg`, `ls21_smg`, `ls12_smg` | SMGs |
   | `sta4_lmg`, `minigun_mk2` | LMG, minigun |
   | `sta19_pistol`, `ls12_pistol`, `m6_revolver` | pistols |
   | `sta61_sr`, `ls70_sr`, `vc101_sr`, `pnv06_sc` | sniper rifles, the charged PNV06 |
   | `vc15_sg`, `ls36_sg`, `buckshot_vc30_sg` | shotguns |
   | `blr08_rl` | rocket launcher |
   | `secfire_grenade_he`, `secfire_grenade_cluster`, `secfire_grenade_mobilemine`, `secfire_homingrocket`, `secfire_shotgun`, `secfire_shotgun_buckshot`, `secfire_shotgun_incendiary`, `secfire_flamethrower` | under-barrel parts |

3. The rows are tried in this order: `<key>:<class>`, then `<key>`, then `class:<class>`. Each row has
   three parts:
   - **R2** at rest;
   - **L2**;
   - **fire**: R2 while an automatic gun is firing. `off` means R2 keeps its rest feel while firing.

   A part a row leaves empty comes from the next row. The class rows are owl-1.4's "Per weapon" bytes,
   checked byte for byte by the test, so a gun without its own row feels exactly as in 1.4.
4. Built-in model rows. These are first guesses from the kind of gun; how they feel still needs a real
   pad:

   | Row | R2 | Why |
   |---|---|---|
   | `lsr44_ar:sniper` | weapon 5-8, 4/6/8 | the LSR44's charged shot: a later, harder break than a sniper rifle's |
   | `sta14` | weapon 4-5, 2/4/6, no buzz | one shot per pull: a short, crisp break |
   | `m6_revolver` | weapon 3-7, 3/5/7 | a long double-action pull |
   | `minigun_mk2` | feedback from 1, 4/5/7; buzz from 2, 4/5/7 at the fire rate | a heavy wall, a strong buzz while it spins |
   | `buckshot_vc30_sg` | weapon 3-6, 5/7/8 | the hardest shotgun break |
   | `pnv06_sc` | feedback from 1, 2/4/6; L2 as a sniper's | resistance over the whole pull while it charges |
   | `secfire_grenade_he`, `_cluster` | weapon 3-6, 3/5/7 | lighter than the BLR08 launcher |

## The tuning file: `user\dualsense-triggers.ini`

This file is optional. The game reads it again within a second of a save, so you can tune while you play.
Each change writes this line to game.log:

```
Runtime: DualSense trigger table: 18 built-in rows; user/dualsense-triggers.ini: read, 3 lines used; lines not understood: 7
```

A second log line, `Runtime: DualSense trigger row: m6_revolver`, tells you which row is in use.

```
# key = R2 ; L2 ; R2 while an automatic fires     (an empty part keeps the built-in one)
m6_revolver     = weapon 4 8 2 3 4 ; ;              # a lighter revolver
sta25_smg       = feedback 1 1 1 2 ; ; vibration 4 1 2 3 0
class:shotgun   = weapon 2 5 3 4 5                  # every shotgun without its own row
lsr44_ar:sniper = ; feedback 3 3 4 5                # only L2 in the LSR44's charged mode
pnv06_sc        = off                               # R2 free for the PNV06
```

| Part | Numbers | Ranges |
|---|---|---|
| `off` | none | |
| `feedback POS S1 S2 S3` | resistance from POS | POS 0-9 |
| `weapon START END S1 S2 S3` | a wall at START that gives way at END | START 2-7, END > START, END at most 8 |
| `vibration POS S1 S2 S3 HZ` | a buzz past POS | POS 0-9, HZ 1-255; in the fire part HZ 0 means the gun's own fire rate (4-30 Hz) |

- S1, S2 and S3 are the strength (1-8) at the Light, Medium and Strong levels of *Adaptive triggers*.
- Keys are case-blind.
- Anything after `#` is a comment.
- A line that is wrong is skipped and reported by its number. Nothing else changes.
- The table holds 64 rows in all: 18 are built in, so a file can add 46 more. Changes to existing keys
  always work.

## Haptics and the light bar

- **Light bar**: unchanged. It shows the game's own colour, which is its health gauge, or your colour, or
  nothing.
- **Rumble**: unchanged. It is the game's two motors, scaled by Vibration %. The DualSense plays these on
  its haptic actuators in rumble mode.
- **True haptics** (the voice coils fed as audio, like PS5 games): not done.
  - Over USB, the DualSense is a 4-channel audio device and channels 3 and 4 drive the actuators. A
    per-weapon fire "click" would mean sending waveforms through WASAPI to that device, in time with the
    shot hook. There is no SDL API for this.
  - Over Bluetooth it needs Sony's undocumented audio-over-HID encoding.
  - This is a separate project. It needs the real pad on USB to build at all, and has a risk of very loud
    output. Proposed only.

## What still needs a real DualSense (Jan)

1. **The feel of each row**, in game, at Light, Medium and Strong:
   - the LSR44 at rest, firing, and in its charged mode;
   - the StA-14, the M6 revolver, a minigun, the VC30, the PNV06, an under-barrel grenade.

   Fix anything that feels wrong in `user\dualsense-triggers.ini` while playing, then send the file back.
   Its rows become the new built-in ones.
2. **The fire buzz at the gun's rate**: does it follow the shots, and does it stop when you stop?
3. **The order of rows**: with the LSR44 in charged mode, the log should say
   `trigger row: lsr44_ar:sniper`.
4. **Bluetooth as well as USB**, and the DualSense Edge if one is around.
5. **Nothing stays stuck**: open the OWL menu, quit and alt-tab. The triggers must come free each time,
   as in 1.4.

## Tests

- `tests/test_pad_trigger_table.c` checks:
  - model keys of every 01.81 AmmoResource name;
  - the class rows give owl-1.4's bytes for every class, level and fire rate;
  - every built-in row is in range and its strengths only rise from Light to Strong;
  - the model rows;
  - the file parser, including 18 kinds of bad line and a full table;
  - a fake pad: nothing sent while off, one packet per change, a new pad sent again, freed when turned off.
- `tests/test_pad_weapon.c` and `tests/test_pad_dualsense.c` still pass, unchanged.
