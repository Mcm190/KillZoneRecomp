# Steam Input templates for OWL

Eight layout files for Steam Input, one per pad type, and what the launcher's **Settings > Add to Steam** and **Install** buttons do
with them. **Not tested inside Steam yet** (no Deck or Steam account was at hand when they were written): the files
follow the format of the templates Steam ships, and a test compares their words with the ones installed on the
developer's PC, but nobody has pressed a rear button yet. Please report what you see.

| File | Pad | What it does |
|---|---|---|
| `controller_neptune_owl_rear_buttons.vdf` | Steam Deck | The same layout on both Steam pads: the pad as the game expects it (View = the game's touchpad button, Menu = pause, trackpads off), plus the four rear buttons commanding the OWL drone: **L4 up, L5 down, R4 left, R5 right**. Each holds the left stick click (L3) and presses a D-pad direction. In game, Automatic button prompts show this pad's own buttons (OWL's "Steam (Deck / Steam Controller)" icons). Hardware: the touchscreen and the Steam and Quick Access buttons stay with Steam. |
| `controller_xbox360_owl_gamepad.vdf`, `controller_xboxone_owl_gamepad.vdf` | Xbox 360 / One | The pad as it is. They only carry the note on how to command the OWL (hold L3 and press the D-pad). |
| `controller_ps5_owl_gamepad.vdf` | DualSense (Edge) with Steam Input on | Touchpad left half click = the game's touchpad button; click the top / bottom / right / left edge of the right half = the four OWL commands; Create = OWL photo mode (F8); Edge back paddles hold the command button. Best with a DualSense: turn Steam Input off for this game, then OWL drives the adaptive triggers, light bar and touchpad itself. |
| `controller_ps4_owl_gamepad.vdf` | DualShock 4 with Steam Input on | Same touchpad use; Share = photo mode. |
| `controller_switch_pro_owl_gamepad.vdf` | Switch Pro | Buttons by position; Capture = photo mode; back paddles, if any, hold the command button. |
| `controller_generic_owl_gamepad.vdf` | Other pads (8BitDo and others) | The pad as it is; back paddles hold the command button: keep one held and press a D-pad direction. |
| `controller_triton_owl_rear_buttons.vdf` | Steam Controller (2026) | The same layout on both Steam pads: the pad as the game expects it (View = the game's touchpad button, Menu = pause, trackpads off), plus the four rear buttons commanding the OWL drone: **L4 up, L5 down, R4 left, R5 right**. Each holds the left stick click (L3) and presses a D-pad direction. In game, Automatic button prompts show this pad's own buttons (OWL's "Steam (Deck / Steam Controller)" icons). Hardware: Capture = OWL photo mode (the Deck has no Capture button). Made without the controller (Steam ships no template for it to compare with). |

The rear buttons work through OWL's *Swipes for pads without a touchpad* option (Controller tab), which must be on
**L3** (its default). OWL turns "L3 + D-pad" into the swipe the PlayStation touchpad would make, because a Steam
Input pad has no touchpad.

## Use them

* In the launcher: **Settings > Install** (Steam Input templates). It copies the files to
  `Steam\controller_base\templates`. In Steam: the game's **Controller settings > Browse configs > Templates**, pick
  the template whose title starts with *OWL:* for your pad (on a Deck: *OWL: Steam Deck, rear buttons command the OWL*).
* By hand: copy the `.vdf` file to `Steam\controller_base\templates` and restart Steam.

## Add to Steam

The launcher's **Add to Steam** button adds the game to your library as a non-Steam shortcut ("Killzone Shadow Fall",
the game's own name, target = the launcher, option `--play`, so no window opens and your saved options are used) in
every Steam account, with a wide picture, a tall one and a hero banner made on your PC from `sce_sys/pic0.png` of your
own game folder, only where that picture is missing: artwork tools (SteamGridDB, Steam ROM Manager, BoilR) find the
game by its name, and their pictures are never replaced. Nothing is downloaded or shipped. Close Steam first (it
rewrites the list when it quits). The old list is kept once as `shortcuts.vdf.owl-before` in the same folder; a second
click adds nothing. A shortcut OWL 1.3 added as "Killzone Shadow Fall (OWL)" is renamed in place and keeps its pictures
(Steam gives it a new id, so its play time and collections may start again under the new name).

## Credit

The rear-button idea comes from Hiliston's Steam Deck edition of the port
(github.com/HilistonGit/killzone-shadowfall-steam-deck, GPL-2.0), which presses View + D-pad in its own build. These files
are written again for OWL's chord; no file of theirs is copied. OWL is GPL-2.0 too.
