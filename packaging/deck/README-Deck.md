# Killzone Shadow Fall, native Steam Deck build (experimental)

A native SteamOS/Linux build of the Killzone Shadow Fall PC port: the game runs without Proton,
on the Deck's own Vulkan driver (RADV). It is built for the Deck's Zen 2 CPU and does not start on
CPUs without AVX2.

**Status:** experimental. On a Steam Deck LCD the build starts, passes its CPU check and the Vulkan test, and
ran the chapters measured below with the Deck profile (2026-12-27 and 12-28, driven over the network).
**Nobody has held the Deck or played the game through on it yet**, and a Deck OLED was never run: expect
problems and report them with the log.

No game files are included. You need your own dump of the game, **version 01.81** (CUSA00190
tested; CUSA00191, CUSA00002 and CUSA00085 accepted untested), the folder holding `eboot.bin`.

## Install

1. Desktop Mode: unpack the archive anywhere in your home folder, for example
   `~/Games/KillzoneShadowFall`.
2. Copy your dump to the Deck (internal storage or SD card).
3. Run `kzsf.sh` (double-click, or `./kzsf.sh` in a terminal). In the launcher choose the dump's
   folder and press **PLAY** once to check that it starts.
4. For Game Mode, in Steam: *Games → Add a Non-Steam Game*, browse to `kzsf.sh`, then in the
   shortcut's *Properties* set the launch options to `--play`. Do not force a Proton version on it.

## Settings

Everything the Windows launcher offers is in `kzsf.sh` (Desktop Mode), and most of it in the
in-game menu (**R3 + L2**). The performance defaults are the Windows ones: the two-stage GPU
pipeline, writes without GPU readbacks and the faster locks.

Deck-specific behaviour:

- With 8 hardware threads or fewer, the game's ordinary threads run at a slightly lower priority
  (nice 2) than the threads that feed the GPU, which are the port's bottleneck. `GOW3_GUEST_NICE=0`
  in the launch options turns it off, `GOW3_THREAD_PRIORITIES=0` turns off all priority changes.
- The launcher does not update itself on Linux (its updates are the Windows releases).

Lower render resolutions (Graphics → Render resolution, or the upscaler quality modes) trade
sharpness for frame rate; they are off by default.

## Deck profile

On a Deck's first start `kzsf.sh` merges the Deck profile into `user/` (`apply-profile.py`, once; a
marker file `user/deck-profile.applied` remembers it, `python3 apply-profile.py user --force` applies it
again). Your other settings stay; the two files are backed up as `*.before-deck`.

OWL takes a machine for a Steam Deck when its board is Valve's and is named `Jupiter` (the Deck LCD) or `Galileo`
(the Deck OLED). Any other Valve machine is set up like a PC. `KZSF_DECK_PROFILE=0` switches the Deck set-up off
(no profile at the first start, *Auto* as on a PC); `KZSF_DECK_PROFILE=1` switches it on for any machine, for a
Deck this version does not know yet. The LCD name was read on a Deck LCD; the OLED name comes from the Linux
kernel's own list and was not tried on an OLED.

| Setting | Deck profile | Why |
|---|---|---|
| Upscaling | none (FSR 3.1 off), frame generation off | FSR 3.1 loses the graphics card on Radeon RX 6000 cards under Windows (Lesca #102 #107 #41 #68 #73 #80, open); not seen in one run on a Deck, but too slow there (see below) |
| Render resolution | 720p, FSR 1 to 1280x800 | 4 Zen 2 cores and 8 RDNA 2 CUs; FSR 1 is a single cheap pass |
| Frame rate | 30 FPS, VSync, frame pacer | steady on the LCD's 60 Hz |
| GPU memory budget | 4096 MB | 16 GB is shared: the game itself peaks near 3.7 GB in the shader warm-up |
| Anisotropy / LOD / shadows | 4x / 75 / standard | the launcher's *Low* preset values: lighter texture and geometry load |

The launcher's **Auto** preset also keeps a Deck (and any RDNA 1/2 card) on native rendering: on Linux it
reads the card's Vulkan name (`RADV VANGOGH` on a Deck).

**30 FPS is the Deck's frame rate for this game.** Measured on a Deck LCD (2026-12-27): with the limit off,
the heaviest view found (the crowd scene that opens chapter 5) runs about 32 FPS (31.8 to 32.7 in 5 runs) with
the chip at its 15 W limit, so there is no room above 30. At the profile's 30 FPS limit that scene held 30
(3 runs), and so did a 15-minute stretch in that chapter, with the chip level at 85 C and the fan at about
5,900 rpm (1 run). The first scene of chapter 1 dipped to 22 to 28 FPS for about 35 seconds (2 runs); with the
limit off it ran 25 to 32 FPS for the same half minute (1 run), so that view is more than the chip can draw at
30, and the limit is not the cause. The opening of the second chapter in the list held 30 with room to spare
(53.5 and 54.0 FPS with the limit off, 2 runs). Lower
settings change this little: anisotropic filtering at *Game default*, LOD 50 and the post effects off gain about 1 FPS in
the crowd scene and make the chapter 1 dip 26 to 29 FPS (2 runs).

**40 FPS does not hold on the LCD.** With the Performance panel at 40 Hz, light scenes run 38 to 39 FPS and
heavy ones 24 to 32 (2 runs each in chapters 1 and 5), which feels worse than a steady 30. If you still want
to try it: set 40 Hz in the Performance panel (... button) and, in the launcher, Graphics -> Base frame rate
to 40 (`base_fps` in `user/launcher.json`). That pair was run twice (2026-12-28): 38 to 39 FPS in a light
stretch, and 24 in one run and 32 in the other in the crowd scene, so 24 to 32 and never 40; with the panel left
at 60 Hz, 39 and 32 with uneven frames (2 runs). *Refresh* (`fps_limit=-1`) is
not 40: the game never takes a screen as slower than 60 Hz. The OLED Deck at 90 Hz with *half*
(`fps_limit=-2`, 45 FPS) is untested. Leave Steam's own frame limiter off: the game paces itself.

**Field of view:** the profile sets 100, the original game's. Raising it above 100 costs frames on the Deck:
a wider view draws more of the level (on a PC, 150 adds about 26 % draws), and the Deck has none to spare.

**Auto gives this profile on a Deck.** The *Auto* graphics preset, *Use the automatic preset* in *Check my setup*
and the 60-second test (*Tune my PC*) all set the picture above (720p with FSR 1, 30 FPS limit, no FSR 3.1, frame
generation off). On a PC with the same chip family they pick the game's own 1080p, which ran 22 FPS in the heaviest view on the Deck (2 runs).

**Frame generation is off and stays off for now.** It only exists together with FSR 3.1, in a picture path
whose smallest output is 1080p; the profile's 720p has no such path. In one test run on a Deck, FSR 3.1
(540p to 1080p) did not lose the graphics card, but its upscale pass alone took 6.5 to 11.5 ms of each frame and
the heavy view ran 28 FPS instead of 32. Frame generation shows extra frames between real ones; it does not
make the game itself faster, and it needs a steady 30 to start from. It was never run on a Deck.

**No AI texture pack on the Deck.** The launcher's AI texture packs hold 2048 and 4096 pixel textures for PCs
with a large graphics card. On a Deck they add nothing to see (the screen is 1280x800 and the profile renders
720p), there is no memory for them (with the game running about 13 of the Deck's 16 GB are in use, measured
2026-12-28), and building one on the Deck's chip would take days (estimated from a desktop card, not measured).
Leave *Texture pack* off.

**Steam Input:** use the *Gamepad* template. The game sees a gamepad (button prompts follow it); R3 + L2
opens the in-game menu. Suggested extras: right trackpad *As Joystick* (fine aim, the game's own look
curve), gyro *As Joystick* while L2 is held, back grips L4/R4 for melee and the Tactical Echo.

**gamescope:** Game Mode is gamescope already; its per-game scaling (Performance panel: FSR or NIS
sharpening) works on top. In Desktop Mode the same picture comes from
`gamescope -W 1280 -H 800 -w 1280 -h 720 -F fsr -f -- ./kzsf.sh --play` with Window size 1280x720 in the
launcher: the game opens its window at that size, not at gamescope's `-w/-h`.

**Overlays and community tools:** MangoHud (`mangohud ./kzsf.sh --play`, or Steam's performance overlay)
and vkBasalt work as Vulkan layers. **lsfg-vk (Lossless Scaling frame generation) needs your own Lossless
Scaling DLL and must not be combined with the game's frame generation** (keep frame generation off when
it is on). On the Deck's own screen, lsfg-vk (Decky) did not turn 30 into 60 in our tests: the made-up
frames reach the compositor less than 2 ms before the real ones and only the real one is shown; its FPS
overlay can read 60 although the screen shows 30. OptiScaler is for the Windows build under Proton only; this native build has no DXGI/DLSS
entry point for it.

## Logs

Each run writes its logs to `user/logs/`. With a crash or a problem, send the newest folder.
