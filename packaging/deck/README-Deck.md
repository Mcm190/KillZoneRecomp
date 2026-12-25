# Killzone Shadow Fall, native Steam Deck build (experimental)

A native SteamOS/Linux build of the Killzone Shadow Fall PC port: the game runs without Proton,
on the Deck's own Vulkan driver (RADV). It is built for the Deck's Zen 2 CPU and does not start on
CPUs without AVX2.

**Status:** the build starts, passes its CPU check and the Vulkan test on a Steam Deck. It has
**not been played through on the Deck yet**: expect problems and report them with the log.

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
marker file `user/deck-profile.applied` remembers it, `KZSF_DECK_PROFILE=0` skips it, `python3
apply-profile.py user --force` applies it again). Your other settings stay; the two files are backed up
as `*.before-deck`.

| Setting | Deck profile | Why |
|---|---|---|
| Upscaling | none (FSR 3.1 off), frame generation off | RDNA 2 loses the GPU with FSR 3.1 / FSR frame generation (Lesca #102 #107 #41 #68 #73 #80) |
| Render resolution | 720p, FSR 1 to 1280x800 | 4 Zen 2 cores and 8 RDNA 2 CUs; FSR 1 is a single cheap pass |
| Frame rate | 30 FPS, VSync, frame pacer | steady on the LCD's 60 Hz |
| GPU memory budget | 4096 MB | 16 GB is shared: the game itself peaks near 3.7 GB in the shader warm-up |
| Anisotropy / LOD / shadows | 4x / 75 / standard | lighter texture and geometry load |

The launcher's **Auto** preset also keeps a Deck (and any RDNA 1/2 card) on native rendering: on Linux it
reads the card's Vulkan name (`RADV VANGOGH` on a Deck).

**40 or 45 FPS:** in Game Mode open the Performance panel (... button), set the refresh rate to 40 Hz, and
set Graphics -> FPS limit to *refresh* (`fps_limit=-1`). The OLED Deck at 90 Hz with *half*
(`fps_limit=-2`) gives 45 FPS. Leave Steam's own frame limiter off: the game paces itself.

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
it is on). OptiScaler is for the Windows build under Proton only; this native build has no DXGI/DLSS
entry point for it.

## Logs

Each run writes its logs to `user/logs/`. With a crash or a problem, send the newest folder.
