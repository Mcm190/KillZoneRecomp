# Killzone Shadow Fall for Linux 

One AppImage: point it at your own dump of the game and it runs, natively, without Wine or Proton.

    ./KillzoneShadowFall-<version>-x86_64.AppImage "/path/to/your/dump"    # remembers the folder and starts
    ./KillzoneShadowFall-<version>-x86_64.AppImage                         # the launcher, for the settings

The folder can be the game, its 01.81 update, or the one that holds both. Settings, saves and the shader cache are
in `~/.local/share/killzone-shadowfall`, or in a `data` folder beside the AppImage if you make one.

![Vekta City in 21:9](docs/images/linux/ultrawide-vekta-city.jpg)

## Which copy of the game

Version **01.81** is needed: a game folder with the update already in it, or the game and its update folder. Tested with:

| Game ID | Region | Version | What was tested |
| --- | --- | --- | --- |
| **CUSA00190** | US | 01.81, update merged in | Recommended. Campaign in English, Elite Mode, map packs against bots, skins |
| **CUSA00002** | Europe | 01.81, as a separate update folder | The start of all ten chapters. The campaign files of this copy were damaged in every language but Russian |

CUSA00191, CUSA00085 and CUSA00008 are accepted too, but nobody has tested them with this build. The ID is in the folder's
`sce_sys/param.sfo` and usually in its name.

`python3 scripts/language_files.py <game folder>` says which languages of your copy are whole. Map packs, skins and the
Insurgent Pack that lie in the game folder are used as they are.

## RecompLauncher

[RecompLauncher](https://recomplauncher.com) sets it up: the only thing it has to ask for is your game folder. The
01.81 update (when it is not beside the game) and your own FSR 4.1 library are optional. Play starts the game, with no
page in between; the first start picks the resolution, upscaler and quality for your screen and graphics card, and the
settings are on the game's page in RecompLauncher as well.

## Settings in the game

Press **Start + Select** together (Share + Options on a PlayStation pad) or Insert. The first tab
has what people change most: resolution and ultrawide, frame rate limit, performance overlay, upscaler, quality and frame
generation. Most of it switches at once; a new output size needs "Apply and restart", which is on the same page.

## Ultrawide

2560x1080, 3440x1440, 3840x1600 and 5120x1440. The view gets wider, nothing is stretched or cut off; the HUD, menus and
films stay in the middle at 16:9. On an ultrawide screen the first start turns it on by itself.

![The landing pad in 21:9](docs/images/linux/ultrawide-landing.jpg)

![A station in Vekta City at 5120 x 1440, 32:9](docs/images/linux/ultrawide-32x9.jpg)

## 120 FPS

Set the frame rate limit to 120 (or any other, or "Monitor refresh"). The game runs at its normal speed. Menus and films
stay at 60, as the game made them. The screen has to show 120 Hz at the chosen resolution: many TVs do that only at 1080p.

Most of the campaign stays near 120 on a Radeon RX 9070 XT, 5120x1440 with FSR 4.1 Quality included. Big fights and the
widest views fall to about 70, and there the processor is the limit, so a lower resolution does not help; frame generation
does.

## FSR 4

FSR 4.1 is included, as [fsr4-vk](https://github.com/Astyyyyy/fsr4-vk)'s library for Vulkan (GPL-3.0) with AMD's MIT-licensed
model, and is what a Radeon RX 9000 gets by default. When it cannot start, the game uses the FSR 4 built into it, and
then FSR 3.1, which is also the default on other cards.

Nothing has to be chosen. Who has another build of `amd_fidelityfx_upscaler_vk.so` can use that instead: **Graphics > FSR
4.1 library** in the launcher, the optional row in RecompLauncher, or

    ./KillzoneShadowFall-<version>-x86_64.AppImage --play --fsr4=/path/to/amd_fidelityfx_upscaler_vk.so

## About this fork

This is a small fork of **Killzone Shadow Fall OWL** by Buser, below, which is where the port comes from, together
with Lesca's port and shadPS4. What this fork adds:

- the AppImage, built in an Ubuntu 24.04 container (`packaging/linux/container.sh`);
- RecompLauncher setup, and a first start that picks the settings by itself;
- FSR 4.1, and the in-game settings on Start + Select;
- finding the game and its update from any of their folders;
- dumps with damaged language files: a language that is whole stands in for them (`scripts/language_files.py`),
  where the game stopped at the first loading screen. Nothing in the dump is changed;
- a test driver for Linux: headless, scripted pad, screenshots, chapter sweep (`tools/linux`).

**[CREDITS.md](CREDITS.md) names everyone whose work is in it.** The licence is OWL's (GPL-2.0-or-later); the packages, which
hold fsr4-vk's library, are as a whole under the GPL version 3. No game files are here. Everything below is OWL's own
README.

---

# Killzone Shadow Fall OWL

**A community PC port of Killzone Shadow Fall (PS4), rebuilt for 2026: true 4K, AI-upscaled textures
made from your own game files, HDR, DLSS, FSR and XeSS, graphics presets, and fixes the original port
didn't have.**

OWL is **Buser's fork** of [Lesca's native Windows port](https://github.com/lesca-191204/killzone-shadowfall-pc)
(v0.8.1). The OWL launcher and everything listed in [CHANGELOG-OWL.md](CHANGELOG-OWL.md) are the
work of Buser; the port underneath is Lesca's and the open-source projects it builds on (see
[Credits](#credits)).

> [!IMPORTANT]
> **This project does not include, and will never provide, any game files.** No game code, art,
> audio, video or other data from Killzone Shadow Fall is in this repository or its releases, and
> none is downloaded by the launcher. To play you need **your own legally obtained copy** of the
> game, dumped from your own PS4 (version **01.81**, CUSA00190 tested). Everything OWL builds from
> the game, such as the AI texture pack, is made on your PC from your own files and stays there.
>
> OWL is not affiliated with, endorsed by or connected to Sony Interactive Entertainment or
> Guerrilla Games. Killzone and Killzone Shadow Fall are trademarks of Sony Interactive Entertainment.

<p align="center">
  <a href="https://youtu.be/oCPl17PPKoc"><img src="https://img.youtube.com/vi/oCPl17PPKoc/maxresdefault.jpg" alt="Video: Killzone Shadow Fall OWL vs Lesca" width="720"></a>
</p>

**[Watch the comparison video: OWL 1.4.1 vs the original port](https://youtu.be/oCPl17PPKoc)** (about 3 minutes). The same scenes one after the other, from the launcher to the light flicker, level-start stutter, frame rate, true 4K, textures and the in-game OWL menu. The original port is labelled in the video; the OWL clips use our recordings.

| The PS4's resolution (1080p scene shown at 4K) | OWL: true 4K (Full resolution, DLAA) + AI texture pack |
|:---:|:---:|
| <img src="docs/images/owl/before-ps4-resolution.jpg" alt="Before: the 3D scene at the PS4's 1080p" width="400"> | <img src="docs/images/owl/after-owl-true-4k.jpg" alt="After: the same moment with OWL at true 4K" width="400"> |

<sub>Chapter 9 (Old Pyrrhus), the same moment from both runs: a crop of the 4K screenshots, enlarged 2×. After = true 4K with the AI texture pack (Best). GeForce RTX 4090.</sub>

## What OWL adds

**New in OWL 1.4.1**
- **At 4K with Full resolution (DLAA), the lights in the lower part of the screen are back:** a band of lights
  was missing in some rooms, with a hard line across the middle of the picture. 1440p and 1800p with Full
  resolution had the same fault lower on the screen. Nothing changes at 1080p and below.
- **FSR 4 comes in every download** (Windows, Linux and Steam Deck), so it also works when the game starts from
  Steam or RecompLauncher without the launcher's download step. If FSR 4 cannot start, the game says so on screen.
- **No new shader wait after the update**: the one changed shader is rebuilt on the Preparing shaders screen.
  Details in the [1.4.1 release notes](docs/release-notes/OWL-1.4.1.md).

**New in OWL 1.4.0**
- **Measured improvements:** see the table below this list.
- **More shaders built ahead of time:** the shipped list is now 12,099 shader variants and 19,057 pipelines (see
  the table below), from my own capture flights through the chapters, the lists players sent since 1.3.0 (14 lists
  from 4 players, named below) and Botzone runs on the 10 base multiplayer maps. Fewer compile stutters at level
  start and in multiplayer and Botzone.
- **No compile stutter on the first camera turn of a level** with DLSS, FSR or frame generation (issue #22): the
  pipelines that write motion vectors are now preloaded too.
- **Fewer frame drops when turning at a wide field of view** (issue #22).
- **HDR output no longer switches off with frame generation** (implemented in 1.4; not yet looked at on an HDR
  screen).
- **More frame limits:** 45, 75 and 90, and three that follow your monitor: *Monitor refresh*, *Half refresh* and
  *Just under refresh* (for G-Sync and FreeSync monitors).
- **Core pinning gives way to other programs** (see [What you need](#what-you-need)).
- **8 GB graphics cards** (issue #18): the launcher greys out scenes too big for the card's video memory, the game
  gives back memory and tries again before it gives up, and after an upscaler failure at a big scene the next start
  uses a smaller one. Not yet confirmed on a real 8 GB card.
- **A new launcher layout** (Play, Graphics, Controls, Help & setup, Advanced) with *Quick settings* on Play, and a
  **first setup** whose 60-second test picks settings for this PC. Nothing is written before you press *Use these
  settings*.
- **Go back to the previous version:** an update keeps the port files you had, and *Advanced > Previous version*
  goes back to them. The updater checks the download's SHA-256 when the release lists one.
- **Picture adjustments:** brightness, contrast, saturation and gamma (live), RCAS or CAS sharpening, a colour-blind
  filter (protanopia, deuteranopia, tritanopia) and a HUD screen area of 90 to 100 %. Neutral by default.
- **Controllers:** Steam Input templates for seven pads (the Steam Controller one was made without the controller),
  Steam button prompts for the Steam Deck and Steam Controller, and the DualSense per-weapon triggers now see which
  weapon you hold.
- **Linux and the Steam Deck:** a native Linux build (no Wine, no Proton) and a Steam Deck profile, both
  experimental. See [On Linux](#on-linux) and [On the Steam Deck](#on-the-steam-deck).

**Measured improvements** (my PC: RTX 4090, Ryzen 7 5800X3D, 32 GB RAM; one run each unless said; other hardware
will differ; the full table is in the release notes):

| What you notice | Before | OWL 1.4 | How it was measured |
|---|---|---|---|
| Level start, chapter 5, first 4K start: shader compile waits / start frame / worst frame of the start | 84 / 475 ms / 1,299 ms | **0 / 191 ms / 191 ms** | before: a build from the 1.3.0 time; after: the earlier 1.4 list (17,593 pipelines) |
| Level start, chapter 8, first 4K start: shader compile waits / start frame | 21 / 582 ms | **0 / 143 ms** (earlier 1.4 list); **17 / 262 ms** (final list, a start short of RAM, see Known issues) | the same |
| Level start, chapter 6, first 4K start: shader compile waits / start frame | 49 / 1,309 ms (earlier 1.4 list) | **0 / 281 ms** | final list |
| Level start, chapter 5, second 4K start of the cache: shader compile waits / start frame | 0 / 170 ms (earlier 1.4 list) | **5 / 420 ms** | final list, another program busy beside it |
| Best texture pack at 4K: the game's peak memory | 28.4–29.3 GB | **19.8–20.8 GB** | 4K |
| The same: lowest free commit | 0.3–0.5 GB | **6.0–6.9 GB** | 4K |
| The same: page file growth | 2–3 GB | **0** | 4K |
| First start after updating from 1.3: shader preparation | a new step in 1.4 | **about 40 s, once** | fast SSD; the final zip over a 1.3.0 folder: 43 s, later starts about 9 s |
| Shader preload on later starts | 58–65 s | **about 7–10 s, depending on the chapter** | before: 4K, every run of four test blocks; after: 1 run each |
| Shaders that ship with OWL | 9,433 variants, 12,156 pipelines | **12,099 variants, 19,057 pipelines** | counted in the list; how we got it: our own capture flights, plus 14 lists from players |
| Every core full of other programs | 28–30 FPS | **51–52 FPS** | chapter 2, FOV 150, 1080p, 60 limit |


The 1.4.1 release notes are in [docs/release-notes/OWL-1.4.1.md](docs/release-notes/OWL-1.4.1.md), the 1.4.0
ones in [docs/release-notes/OWL-1.4.0.md](docs/release-notes/OWL-1.4.0.md); every change is in
[CHANGELOG-OWL.md](CHANGELOG-OWL.md).

**Picture**
- **True 4K.** "Full resolution (DLAA)" draws the 3D scene at the full output size, with the HUD,
  menus and videos still drawn correctly. The original port's resolution patch, which broke the HUD
  counters and zoomed videos above 1080p, is retired.
- **AI texture pack, built on your PC.** The launcher reads the textures straight out of your game
  files (no playthrough needed) and upscales them with Real-ESRGAN: *Quick*, *Balanced* or *Best*.
  Best also resizes surface bump and material maps, without AI, so lighting stays correct. A full
  Best pack is about 18,600 textures and takes a few hours on a fast graphics card; you can stop it
  and carry on later.
- **HDR output** (HDR10), with an adjustable paper white.
- **SMAA** edge smoothing for when no upscaler runs.
- **Graphics presets:** *Auto* reads your graphics card and picks the upscaler (DLSS on GeForce RTX,
  FSR 4 on Radeon RX 9000, FSR 3.1 elsewhere) and a preset for its video memory. *Low*, *Medium*,
  *High*, *Ultra* and *Custom* are there too, in the launcher and in the in-game menu.
- **Intel XeSS** upscaling in the upscaler list, on most recent graphics cards (made for Intel Arc;
  Auto does not pick it, as it is not tested on Arc yet). Upscaling only: Intel's XeSS frame
  generation exists for DirectX 12 only, and OWL runs on Vulkan.
- **AMD FSR 4.1.2** through AMD's own SDK files: **experimental, not yet run on an AMD card**. The
  launcher downloads AMD's files only after your click; without them the game uses FSR 4 as before.

**Fixes**
- **No more one-frame lighting flashes** (a stale texture-cache bug that made lamps and the ambient
  light flicker several times a second).

**Smoothness**
- **Shaders built ahead of time:** OWL ships a list of 12,099 shader variants and 19,057 pipelines (made from players'
  lists, Botzone runs and a sweep of every chapter) and builds them from your own game files before the first frame: about a
  minute once, then about 20 seconds more at each start (it can be switched off). That means fewer compile pauses
  when a level shows something new; it does not remove every stutter.
- **Share your shader list** (see below): each release builds more shaders ahead of time.
- **Frame generation** (DLSS and FSR 3.1) that really adds frames: about twice the FPS on screen. Since 1.4 HDR output can
  stay on with it: implemented, not yet looked at on an HDR screen (about 33 MB of video memory per generated
  frame at 4K; `GOW3_FG_HDR=0` switches HDR off while frame generation is on, as in 1.3). 3x and 4x are offered on GeForce RTX 50 cards and are untested.
- **Even frame pacing**, uncapped loading screens, and on Intel hybrid CPUs (12th gen and later) the
  graphics threads get performance cores of their own.

**Speed and feel**
- **Profile-guided build:** the game's code is optimised for how it actually runs (about 10-13% more
  FPS), plus CPU speed fixes taken from BlackPope215's fork (about 17-22% more FPS in our tests).
- **NVIDIA Reflex** for lower input delay, and **AMD Anti-Lag 2** on Radeon (RX 5000 or newer; off by
  default). Not tested on a Radeon under Windows. On the Linux PC (RX 9070 XT, 2 runs) the game log shows the
  driver holding the game before it reads input; how much input delay that saves was not measured.
- **DualSense:** optional adaptive triggers, gyro aiming, and the light strip (the game's colours,
  your own, or off).

**Controls**
- **Mouse aiming that feels like a PC shooter:** turn smoothing off for the mouse (1:1 turns), aim
  assist, aim-down-sights sensitivity and sprint turn speed, set separately for mouse and keyboard
  and for the controller.
- **OWL stick aiming:** the right stick turns in step with how far you push it, like the mouse.
- **Rebind keys and buttons in game** (Insert menu); button prompts follow at once, keypad keys
  included.

**Extras**
- **Photo mode (F8):** free camera, frozen world, no HUD.
- **7.1 surround** for spatial sound on headphones (Windows Sonic, Dolby Atmos, DTS Headphone:X).
- **DLC folders:** add your own extracted map packs, co-op packs and unlocks. Packs that lie in the game folder itself
  (one folder each) are found without it.
- **Trophies:** earn them in game with a PS4-style pop-up and chime (you can turn pop-ups off in the Insert menu). A new Trophies page in the launcher lists them by grade, with the date you earned each one. Trophy names and descriptions need your own trophy key, entered on the Trophies page (it links to where to find it). Without the key, trophies still unlock, but show as "Trophy #12" and so on instead of their real names.

**Launcher**
- A clearer launcher: five pages (Play, Graphics, Controls, Help & setup, Advanced) with *Quick settings*
  on Play, short help on every option, and HDR, Reflex and SMAA next to everything else.
- **Check my setup:** game files, version and region, paths, driver, video memory, disk space and
  more, each problem with a fix in plain words.
- **Create support file** (Help & setup): one zip with your logs, options and PC parts, without your
  Windows user or PC name. **Benchmark results** from your last session, and **auto-undo** if new options break
  the game.
- Frame rate limits of 30, 45, 60, 75, 90, 120, 144, 240 or unlimited, plus *Monitor refresh*, *Half refresh*
  and *Just under refresh* (138 at 144 Hz, 59 at 60 Hz).
- **RecompLauncher** can install, update and start OWL.
- The launcher's updates come from OWL's own releases only, and a download must match the SHA-256 its
  release lists, or nothing is installed (a release that lists none gets a size check only).

The [changelog](CHANGELOG-OWL.md) has every change, with how each one was found and measured.

<p align="center"><img src="docs/images/owl/launcher-graphics.png" alt="The OWL launcher: Graphics page with the Ultra preset" width="800"></p>

## Screenshots

| | |
|:---:|:---:|
| <img src="docs/images/owl/gallery-vekta-city.jpg" alt="Vekta City from the free camera: white towers and a helipad in afternoon sun, no HUD" width="400"> | <img src="docs/images/owl/gallery-firefight.jpg" alt="A forest firefight frozen in photo mode, with Helghast soldiers in sun rays" width="400"> |
| Vekta City, free camera (chapter 4) | A firefight frozen in photo mode (chapter 2) |
| <img src="docs/images/owl/gallery-owl-tab.png" alt="The pause menu's OWL tab listing its nine pages, from Display to Check my setup" width="400"> | <img src="docs/images/owl/gallery-frame-generation.jpg" alt="A firefight with frame generation on; the OWL counter in the corner reads 120 FPS" width="400"> |
| The OWL tab in the pause menu | Frame generation 2x: 60 rendered frames, 120 on screen |
| <img src="docs/images/owl/gallery-button-prompts.png" alt="The main menu with PS4, Xbox, Nintendo, DualSense and keyboard button icons, and the launcher setting that picks them" width="400"> | <img src="docs/images/owl/gallery-photo-mode.jpg" alt="The same moment twice: the normal view with the HUD, and photo mode with the HUD hidden" width="400"> |
| Button icons for PS4, Xbox, Nintendo, DualSense or keyboard | Photo mode (F8): time stops and the HUD goes away |
| <img src="docs/images/owl/gallery-launcher-controller.png" alt="The launcher's Controls page with the DualSense options: adaptive triggers and player lights" width="400"> | <img src="docs/images/owl/gallery-launcher-xess.png" alt="The launcher's upscaler list opened: AMD FSR 3.1, AMD FSR 4, NVIDIA DLSS and Intel XeSS" width="400"> |
| DualSense options in the launcher | New in 1.3: Intel XeSS joins FSR and DLSS |

<sub>OWL 1.3.0 on a GeForce RTX 4090 at 2560x1440, Ultra, DLSS Full resolution (DLAA).</sub>

## What you need

OWL runs on Windows PCs with a Vulkan 1.3 graphics card (for Linux and the Steam Deck, see [On Linux](#on-linux) and [On the Steam Deck](#on-the-steam-deck)). On Windows it has been tested on one PC, so the table says honestly what was really tried.
"Simulated" means a big card was made to behave like a smaller one for a test; "estimate" means a careful guess from how the game works, not a test.

| | Minimum | Recommended | Best |
|---|---|---|---|
| Aim | It starts and plays at 1080p on the Low preset. No promises. | 1080p, aiming for 60 FPS | 1440p or 4K, upscalers, the AI texture pack |
| Graphics card | Vulkan 1.3, 6 GB of video memory. *4 GB: simulated only, experimental.* | Vulkan 1.3, 8 GB of video memory. *Simulated; not yet confirmed on a real 8 GB card.* | 12 GB or more. *Tested on a GeForce RTX 4090 only.* |
| Processor | 6 cores / 12 threads (about Ryzen 5 3600 or Core i5-10400). *Estimate.* 4-core processors are not recommended; reports welcome. | 8 cores. *Estimate.* | Ryzen 7 5800X3D or faster. *Tested (the only processor tried).* |
| Memory (RAM) | 16 GB, Windows page file on automatic. *8 GB not tested.* | 16 GB | 32 GB. *Tested.* |
| Disk space | About 55 GB for the game dump, plus OWL (about 0.4 GB) and its shader cache (about 19 GB on disk, in about 33,000 files, once the full shipped list has been built; measured on one PC; it can live on another drive: Advanced > Storage) | same | plus the AI texture pack (size: to measure) |
| System | Windows 10 (1903+) 64-bit. *Not tested on Windows 10.* | Windows 11 64-bit | Windows 11 64-bit |
| Game | Your own dump of Killzone Shadow Fall, version 01.81 (US, CUSA00190). Other versions and regions are untested. | | |

**AI texture pack and video memory**
- *Best* pack: for graphics cards with 24 GB of video memory. It has only been run on the 24 GB RTX 4090 here.
- *Best* pack memory, fixed in 1.4: after a texture was uploaded to the graphics card, its data stayed in RAM a
  second time (1.3.0 too), so the game climbed to 28-29 GB at 4K and the page file grew. 1.4 releases that copy:
  see the table under *What OWL adds*, and the release notes for the whole story.
- *Balanced* pack: not run on a 16 GB graphics card yet. On a *simulated* 16 GB RAM PC (my PC with only 16 GB of
  memory left free; 4K, FSR Quality, prologue, one run) it plays, but tight: the game's peak 13.9 GB, lowest free
  commit 59 MiB, page file +4.1 GB. The *Best* pack is not promised with 16 GB of RAM. A page file that cannot grow
  is an untested risk.
- The launcher warns when *Best* is chosen with under 24 GB of RAM: a bold red *Warning:* next to the pack choice
  and one more question, *Use Best anyway*. With the confirm, Best builds and plays as before; a bug report then
  says so. On Linux the *Check my setup* row, the game's log line and the bug-report line were checked on the
  Steam Deck (1 run each; its 16 GB reads as 15 GB, so it gets the warning). Not tested: a person clicking
  *Use Best anyway* on the Deck, a real Best pack on the Deck, other 16 GB PCs, and playing long with Best.
- The launcher greys out scenes that do not fit your card's video memory, with a plain reason: scenes above 1440p
  are greyed under 9000 MB and marked as tight under 12000 MB (starting values). *Check my setup* warns too, and
  the "I know what I'm doing" override unlocks them as before. On one player's 8 GB card a native 4K scene crashed
  in a level load while 1440p ran (issue #18).

- **Tested on:** GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11. True 4K (DLAA) with the Best texture pack runs at about 77-93 FPS in chapter 2. We cannot say what other hardware will do. **NVIDIA is what we tested; AMD and Intel reports are welcome.**
- **Small graphics cards:** with a 4090 held to 4 GB, the first part of chapter 2 ran at 60 FPS without running out of memory. That is a simulation: a real 4 GB card may still struggle or close.
- **720p:** the *Render resolution* list has 720p. It makes the game lighter for the graphics card's speed; it does not save video memory.
- **Windows memory:** the game asks Windows for about 5.5 GB at start and needs a lot of free virtual memory (RAM plus page file) while a level loads, up to about 15-18 GB on our PC. If the game closes with "error 1450", turn on *Automatically manage paging file size for all drives* (Settings > System > About > Advanced system settings > Advanced > Performance Settings > Advanced > Virtual memory) and restart, and keep some free space on drive C:. With little free memory the first-run shader warm-up is shortened or skipped on its own.
- The launcher's **Check my setup** shows your video memory, free disk space and Windows virtual memory, and greys out options your card probably cannot handle. Leave the preset on **Auto**.
- **Intel graphics:** OWL has an Intel compatibility mode (Graphics > Compatibility > *Intel compatibility*,
  Automatic on Intel graphics; `GOW3_INTEL_COMPAT`). Issue #14 (a black picture on a Core Ultra integrated GPU) and
  issue #29 (white dots on an Arc A750) are being worked on with test builds. Nothing is confirmed fixed on Intel
  hardware yet: no Intel card was available here. What players reported is in [docs/TESTED-ON.md](docs/TESTED-ON.md).

**Core pinning gives way to other programs (new in 1.4).** The game keeps its three busiest graphics threads
on a CPU core each. If another program fills one of those cores, the game now lets Windows run the threads
wherever there is room, and takes the cores back by itself when they are free again (it checks every 5 to 30
seconds). On an idle PC nothing changes. Measured on one PC (Ryzen 7 5800X3D): with every core full of other
work, see the table under *What OWL adds*. Not tested on Intel P/E-core CPUs or on CPUs with 6 cores or fewer.

| Environment variable | What it does |
|---|---|
| (not set) | Cores are kept, and given up while other programs fill them |
| `GOW3_PIN=hold` | Cores are always kept (the behaviour before 1.4) |
| `GOW3_PIN=0` | No core pinning at all |

## Getting started

1. Download the latest zip from [Releases](../../releases/latest) and unzip it anywhere outside
   "Program Files". For 1.4.1 that is `KillzoneShadowFall-OWL-1.4.1-windows.zip`, 193,659,126 bytes, SHA-256
   `0cc949e31afaf8a1d328c143cbcf35761b36024ff6fbdc7de94cbe5daebf2541`
   ([VirusTotal: 0 of 51 engines flagged it](https://www.virustotal.com/gui/file/0cc949e31afaf8a1d328c143cbcf35761b36024ff6fbdc7de94cbe5daebf2541)). (RecompLauncher can install and update OWL too, but it can take a little while
   to show a new version; the Releases page always has the newest.)
2. Open **Killzone Shadow Fall OWL.exe** and choose your dump's folder (the one holding `eboot.bin`). The first
   setup checks the game files and offers a 60-second test that picks settings for this PC; you can skip it.
3. Leave the graphics preset on **Auto**, or pick one.
4. Optional: *Graphics → AI texture pack → Build*. It downloads two free tools once (texconv, about
   1 MB, and Real-ESRGAN, about 45 MB) and runs in the background.
5. Press **PLAY**. In game, open the **OWL** tab in the main menu's Settings or the pause menu's
   Options, or press **Insert** (**Select + Start** together on a controller) for the OWL menu.

Your saves and settings live in `user\` next to the launcher, and updates never touch them.

**First start after updating from 1.3: about 40 s of shader preparation, once.**
- **What you will see:** before the menu, a loading screen titled **Shader preloading**, with a bar and counts.
- **Why:** 1.4 checks whether your shader cache was ever filled from the list that ships with OWL. A cache that
  was only filled by playing (for example after a start in low-memory mode) gets the list now, so those shaders
  no longer have to be built in the middle of a level. Nothing in your cache is removed.
- **How long:** about 40 s, once (43 s with the final zip extracted over a 1.3.0 folder, at 1080p); later starts
  take about 7-10 s, depending on the chapter. Measured on one PC with a fast SSD, 1 run each; a slower disk or CPU takes longer. This start peaks at about 3 GB of memory. On
  a Steam Deck the very first start takes about 3 minutes while shaders are prepared (a fresh install, 1 run).
- **If it looks stuck:** wait. Closing the game during this step is safe: the next start finishes the job, and the one
  shader being built at that moment is built later, when the game needs it.
- **To turn it off:** set the environment variable `GOW3_WARMUP_LATE_SEED=0`. The game then starts as before and
  builds those shaders while you play, which means more short pauses in a level.

## On Linux

OWL 1.4.1 runs on Linux two ways: the **Linux build** (new in 1.4.0: the game runs natively, no Wine, no Proton;
experimental), or the **Windows build under Proton**. Everything below was checked on a Radeon RX 9070 XT with
Bazzite, the Steam Deck lines on a Steam Deck LCD; the launcher shows the same notes in *Advanced → On Linux*.

**Get the Linux build**
- Download `KillzoneShadowFall-OWL-1.4.1-linux-x86_64.tar.gz` and the `.sha256` file beside it from
  [Releases](../../releases/latest). `sha256sum -c KillzoneShadowFall-OWL-1.4.1-linux-x86_64.tar.gz.sha256` says
  `OK` when the download is complete and unchanged. The 1.4.1 package is 120,001,020 bytes, SHA-256
  `432d3d17b77cf2fcc17f3e9e598da35ae9f19a81fbb5ae98a64993a28ca933a4`.
- Unpack it and run `install.sh`. It installs to `~/Games/KillzoneShadowFall-OWL`, asks for no administrator
  password (no root), and adds a menu entry and a Desktop icon. Your saves and settings live in `user/` there.
- There is no automatic update on Linux. To update, run the new package's `install.sh`; the version you had is
  kept, and `undo-update.sh` goes back to it (one step back is kept). `uninstall.sh` removes OWL and asks before
  it deletes your saves and settings.
- It needs a 64-bit Intel or AMD processor and a graphics card with a Vulkan 1.3 driver. Tested on one PC only:
  Bazzite, Radeon RX 9070 XT with Mesa 26.3, Ryzen 7 5800X3D, a 4K TV. The full guide is `README-Linux.md` in the
  package ([packaging/linux/kzsf-folder/README-Linux.md](packaging/linux/kzsf-folder/README-Linux.md)).
- RecompLauncher on Linux uses `KillzoneShadowFall-OWL-1.4.1-linux-x86_64.AppImage` (101,730,808 bytes, SHA-256
  `e4c26a2ec4ed947e56209b3eb165618081ae6d1726e7a64d031c6a0bad212aa8`, with its own `.sha256` file). It holds the same
  program files as the package; starting it through RecompLauncher has not been tried yet.

**Same as Windows**
- The game's menus and the OWL tab in its Options open as on Windows.
- Cheats, the free camera, photo mode and the experimental third-person camera.
- Field of view, the frame limits, and the 60 FPS caps for menus and movies.
- Video memory handling for 8 GB cards (checked by limiting a 16 GB card), and the shader warm-up when a chapter
  starts.
- Sound (through PipeWire), FSR 4 and FSR 3.1 upscaling up to 4K, AMD Anti-Lag 2, Botzone.
- Frame generation (FSR 3.1, 2x): two frames shown for each game frame.
- AI texture packs: built on Linux with OWL's own upscaler; a pack built on Windows loads too.
- A DualSense on a USB cable (PlayStation icons, light bar, adaptive triggers, rumble), and other pads through
  Steam Input (checked with an 8BitDo Ultimate 2).
- FSR 4.1 through fsr4-vk (Radeon RX 9070 XT).

**Different, and why**
- DLSS and XeSS need Windows DLLs, so the Linux build lists FSR; the greyed choices say why.
- FSR 4.1 is included (fsr4-vk); when it cannot start, the game uses its built-in FSR 4.
- NVIDIA cards: use the Windows build under Proton for now (DLSS needs it). The Linux build on NVIDIA is
  experimental.
- HDR needs the game started from Steam (gamescope, for example Game Mode).
- Steam Deck: the Deck profile is applied on the first start (720p with FSR 1, 30 FPS). FSR 3.1 and frame
  generation stay off there. At 720p the menu footer and the loading tip can sit high or be cut off (see Known
  issues).

**Not tested yet**
- A DualSense over Bluetooth, and how its adaptive triggers and rumble feel.
- A Steam Deck by hand: a Deck LCD ran a level at 30 FPS with the Deck profile (2026-12-27), and the 1.4.0 package
  was installed and started on it (1 run), both driven over the network; nobody held it, looked at its screen or
  listened.
- Also not tried on the Deck: the game on its own screen or from a Steam tile, the launcher's folder button, Add
  to Steam with 1.4.0, an update or undo-update.sh over an older install, play on battery, and play past the first
  minute.
- NVIDIA cards (the Linux build, and the Windows build under Proton).
- Long sessions.

**Start it from Steam or Game Mode**
1. Close Steam completely (Steam menu → Exit).
2. In the launcher, *Advanced → Add to Steam*: the game is added as a non-Steam game called "Killzone Shadow Fall", with its picture (artwork tools such as SteamGridDB find it by that name; their pictures are kept).
3. Open Steam (or switch to Game Mode) and start **Killzone Shadow Fall** from your library.

With the Windows build under Proton on an NVIDIA card, set the game's launch options to
`PROTON_ENABLE_NVAPI=1 %command%` (*Check my setup* reminds you when DLSS did not start).

**Not proven on Linux**
- Intel graphics cards on Linux (and NVIDIA, above).
- Other Linux systems than Bazzite (Ubuntu, Fedora, Debian, SteamOS desktop, GNOME desktops).
- DLSS and XeSS in the Windows build under Proton.
- *Add to Steam* pressed in the launcher on a real Steam (its code is tested on copies of a Steam folder).
- Anything a person clicks: the launcher page was driven by a script, not opened in a browser, and `install.sh`,
  `undo-update.sh` and `uninstall.sh` were run from a terminal, not double-clicked.

## On the Steam Deck

OWL 1.4.1 has a Steam Deck profile for the native Linux build (experimental).
Deck players download the Linux package (`KillzoneShadowFall-OWL-1.4.1-linux-x86_64.tar.gz`) and install it in
Desktop Mode as for Linux, above. It carries the Deck profile, and `install.sh` gives you `undo-update.sh`.
1.4.1 also has a Deck folder, `KillzoneShadowFall-Deck-1.4.1-deck.tar.gz` (88,810,461 bytes, SHA-256
`c6356c7626cd3e69aaedf66de80b95d570b22db5eaddc95e0853bdc0114c4e74`): unpack it and run `kzsf.sh`, as
[packaging/deck/README-Deck.md](packaging/deck/README-Deck.md) describes. It has no `install.sh`, so no menu
entry and no `undo-update.sh`.

On a Deck's first start the Deck profile is applied once. Your other settings stay, and the two settings files are
backed up as `*.before-deck`.

**Installed and started on the Steam Deck** (Deck LCD, the 1.4.0 package, 1 run): a fresh install (273 MB), the
Deck profile applied by itself, chapter 1's first scene at 30 FPS, and `uninstall.sh --keep`, which removed the
program and kept `user/`. **The very first start takes about 3 minutes while shaders are prepared** (19.7 s to
fill the new cache, 49.8 s of warm-up, then the menu); the second start's warm-up took 2.6 s.

| Setting | Deck profile |
|---|---|
| Render resolution | 720p, FSR 1 to 1280x800 |
| Frame rate | 30 FPS limit, VSync, frame pacer |
| GPU memory budget | 4096 MB |
| Anisotropy / LOD / shadows | 4x / 75 / standard |
| Upscaling | no FSR 3.1, no frame generation |

The *Auto* preset, *Use the automatic preset* in *Check my setup* and the 60-second test give the same picture on
a Deck. OWL knows a Deck by its board name. `KZSF_DECK_PROFILE=0` switches the Deck set-up off (no profile, *Auto*
as on a PC); `KZSF_DECK_PROFILE=1` switches it on for any machine.

**Measured on a Deck LCD**, with the profile (2026-12-27 unless said):

| Where | Result | Runs |
|---|---|---|
| Chapter 5 crowd scene, limit off | about 32 FPS (31.8 to 32.7), chip at its 15 W limit | 5 |
| The same scene at the profile's 30 limit | held 30 | 3 |
| 15 minutes in that chapter at the 30 limit | held 30, chip at 85 C, fan at about 5,900 rpm | 1 |
| First scene of chapter 1 | dipped to 22 to 28 FPS for about 35 seconds | 2 |
| The same, limit off | 25 to 32 FPS for the same half minute (one window at 18.6 in the second run) | 2 |
| Opening of the second chapter in the list | held 30 with room to spare (53.5 and 54.0 FPS with the limit off) | 2 |
| Panel at 40 Hz | light scenes 38 to 39 FPS, heavy ones 24 to 32: 40 does not hold | 2 each, chapters 1 and 5 |
| The game's own 1080p, heaviest view | 22 FPS (22.4 and 22.5) | 2 |
| First scene of chapter 1 after a fresh install of the 1.4.0 package (2026-12-29) | 30 FPS (mean 29.7, lowest 25.8), 1 compile wait of 54 ms, chip at most 74 C | 1 |
| Very first start of that install, to the menu | about 3 minutes (19.7 s filling the cache, 49.8 s warm-up) | 1 |
| From pressing Start (Normal) to chapter 1, the same install | 85 s | 1 |
| Shader warm-up | the game peaks near 3.7 GB of GPU memory | not recorded |

| Choice | The Deck profile | Instead | Runs |
|---|---|---|---|
| Lower graphics settings: crowd scene / chapter 1 dip | about 32 FPS / 22 to 28 FPS | **about 1 FPS more / 26 to 29 FPS** | 2 |
| FSR 3.1 (540p to 1080p) instead of FSR 1, the heavy view | 32 FPS | **28 FPS** (its upscale pass alone took 6.5 to 11.5 ms of each frame) | 1 |

**Not proven on the Deck**
- A Deck OLED was never run.
- Nobody held the Deck: it was driven over the network, so its buttons, the sound and the launcher page in
  Desktop Mode were not tried.
- No battery numbers, and no play on battery.
- Frame generation was never run on a Deck.
- The game has not been played through on the Deck.
- The 1.4.0 install check ran in a gamescope with no screen: nobody looked at the Deck's screen or listened, and
  the game was not started from a Steam tile.
- Not tried on the Deck: the launcher's folder button, *Add to Steam* with 1.4.1, and play past the first minute.
  An update from 1.4.0 to the 1.4.1 package, `undo-update.sh` back to 1.4.0 and the update again were run by
  script (12 of 12 checks, 1 run, 2026-12-30): the saves and the Deck profile were kept. The same ran with the
  1.4.0 package over an earlier 1.4 install.

The Deck measurements and settings are in [packaging/deck/README-Deck.md](packaging/deck/README-Deck.md); the
Deck folder that guide describes is the `KillzoneShadowFall-Deck-1.4.1-deck.tar.gz` download (new in 1.4.1).

## How OWL was made

- **The base:** Lesca's port runs the game's own PS4 code natively on the PC's CPU and translates its
  graphics to Vulkan with the [shadPS4](https://github.com/shadps4-emu/shadPS4) video core. It grew out
  of the native-port technique of the Bloodborne, Uncharted, inFAMOUS and God of War III PC ports.
- **Built with:** C and C++ (clang, MSYS2 CLANG64), Vulkan, Python with pywebview for the launcher,
  AMD FSR 3.1 / FSR 4 and Anti-Lag 2 (the `VK_AMD_anti_lag` Vulkan extension), NVIDIA DLSS and Reflex,
  Intel XeSS, and Real-ESRGAN plus Microsoft's texconv
  for the texture packs.
- **Made with Claude.** OWL was developed by Buser with [Claude Code](https://claude.com/claude-code),
  Anthropic's AI coding assistant. Buser set the goals and priorities, played and tested every
  build, and approved each change. Claude wrote the code and the fixes, reverse-engineered the
  bugs (frame captures, disassembly, A/B benchmarks), and wrote the documentation. Commits co-written
  with Claude say so in their message.
- **Measured, not guessed:** speed changes were benchmarked with alternating runs at the same spot,
  and picture fixes were checked with captures before and after. The numbers are in the changelog.

## Help make OWL smoother: share your shader list

OWL ships a list of shaders it builds before you play, but it doesn't cover every level yet. Since
1.2, the launcher can prepare a list of the shader pipelines your game built that OWL's list lacks.
Press **Send on GitHub** on the Home page: it saves the file and opens a ready-made issue form, where
you drag the file in and submit. **See what's sent** shows the exact list first (shader IDs and
settings in hex, no personal data or game files). Each release then builds more shaders ahead of
time, so everyone gets fewer stutters.

The level-start numbers above come from my own automated capture flights through the chapters. Players' lists show
combinations those flights never see, on other hardware and settings. Every list players sent by
13:15 (US Eastern time) on 29 December 2026 is in 1.4.0, and 1.4.1 ships the same list: 14 lists from 4 players,
@Admiralbison (issues #21 and #23), @MonoPhantom (issue #25), @akashraj1988 (issues #30, #33, #34, #37, #41 and #42) and @alinaji97
(issues #32, #35, #36, #38 and #40). Lists sent after that go into 1.5. With the final list, the first 4K start of
chapter 6 had no shader compile waits (281 ms start frame; 49 waits with the earlier 1.4 list); one PC, one run
each.

| The shipped shader list | 1.3.0 | 1.4.0 |
|---|---|---|
| Shader variants | 9,433 | **12,099** |
| Pipelines (lines in the list) | 12,156 | **19,057** |
| Different pipelines in it | not counted | **18,894** |
| Shader lists from players, sent since 1.3.0 | none | **14 lists from 4 players** |

Please keep sending yours: turn on **Prepare my shader list** in the launcher, then send it from Home.

## What's next

1. **Real-hardware tests:** 4, 6 and 8 GB graphics cards, AMD and Intel, Windows 10, RTX 50 frame generation (3x/4x);
   on Linux, NVIDIA and Intel cards and other systems than Bazzite; a Steam Deck by hand and a Deck OLED.
2. **More shader and stutter work:** the rest of the freeze when a level starts, the shaders a level
   builds in its first frames, and more coverage from the lists players send.
3. **Updates from shadPS4 and AMD:** the remaining safe shadPS4 changes, AMD-focused shader fixes,
   and FSR 4.1.2 (in 1.4 as an experimental option; it still needs a Radeon tester on Windows).
4. **Visual bugs:** the over-bright room, close-up NPC faces, the lighting pulses when enemies fire
   (Lesca's issues #116, #117, #126).
5. **Real HDR with frame generation** (the two can be on together since 1.4; it needs looking at on HDR screens),
   and real XeSS upscaling in play.
6. **Sun shadow quality** and **controller extras** (touchpad swipes for pads without a touchpad): first
   versions are in 1.4 and need tuning and testers.
7. **Looking into:** a third-person camera (experimental), more bots and co-op (research only),
   and more Linux and Steam Deck testing (both are in 1.4 as experimental builds).

## Known issues

- Not fixed: the visual problems above, and issue #19 (the game closing right after the shader step on one
  PC; since OWL 1.3 a log line helps find it).
- Rarely, a level start runs short of RAM: when the graphics driver's own cache has lost part of OWL's shaders,
  OWL loads them from its own stored copies and that start needs far more memory (up to 11.7 GB instead of about
  3 GB on a 32 GB PC), leaves some shaders to the game and has more shader waits. Seen in 4 of 172 test starts,
  with older shader lists too; in the two newest of them the game kept running. Not fixed in 1.4.1. 1.4.0 added one
  small guard in this path: the shader preload now switches to its stored copies only after two slow groups of
  64 shaders in a row, not one (on my PC a single slow group had made it load thousands of stored copies of about
  2 MiB each, for no gain in speed). It is unit-tested only and never had a game run, because a driver cache that
  has lost shaders could not be made to happen on purpose; it does not fix this start.
- At 720p on a 16:10 screen, which includes the Steam Deck (1280x800), the menu footer and the loading tip can sit
  high or be cut off (the Select button shifted left). Not seen on 16:9 screens. A Deck-only fix was tried: it
  costs about 8 FPS at the 30 FPS preset, so it was not shipped; a better fix is planned for 1.5.
- 8 GB graphics cards (issue #18): the 1.4 video memory changes are not yet confirmed on a real 8 GB card.
- Intel graphics: issues #14 and #29 are still open (see [What you need](#what-you-need)).
- AMD cards under Windows: none was run here, so Anti-Lag 2 and FSR 4.1.2 are not tested on a Radeon under Windows.
- HDR output together with frame generation is implemented in 1.4 and has not been looked at on an HDR screen yet.
- Bullet marks: shots leave dark marks (decals, not see-through holes) that stay on walls and floors; tested on concrete for over a minute; on metal they can be faint or missing. One test, 1080p only.
- Lighting: some players may still see small brightness pulses when enemies fire and distant lights flickering in firefights; not traced yet.
- EU copies (CUSA00002) may still close at the campaign start: please send the game log.
- The first time you reach an area, effects can appear a moment late while their shaders compile (fewer than before).
- FSR 4 freezes for a few seconds the first time you enter a level.
- Multiplayer is a beta, tested between copies on one PC; don't open the Co-op (Intercept) tab.
- Windows: tested on one PC (NVIDIA RTX 4090); AMD and Intel reports are very welcome. PCs with 8 GB of RAM are not tested.
  Linux: one PC (Radeon RX 9070 XT, Bazzite) and a Steam Deck LCD driven over the network.

## Reporting bugs

Open an [issue](../../issues) with what happened and where (chapter), your graphics card, CPU and
driver, and the session's folder from `user\logs\` (launcher **Logs** button). For crashes or
picture errors, first try with *Advanced → Performance* turned off and say whether it still happens.

## Building from source

Windows with MSYS2 CLANG64: `bash build.sh` builds the game program (it uses the profile in `pgo\`
when there is one), and `bash packaging/windows/package_kzsf.sh` builds the release zip. The full
steps, including the icon made from your own dump and the optional DLSS bridge (Visual Studio 2022
and the NVIDIA DLSS SDK), are in [packaging/windows/README.md](packaging/windows/README.md) and the
[changelog's build notes](CHANGELOG-OWL.md#building-windows).

## Credits

- **Buser**: the OWL fork and launcher.
- **Claude** (Anthropic), through Claude Code: code, fixes and documentation for OWL, under Buser's direction.
- **Lesca**: the Killzone Shadow Fall PC port OWL is built on: module loader, PS4 clock fix,
  tessellation and texture fixes, fonts, VRAM reduction, shader stutter fix, FSR / DLSS, frame
  generation, mouse aim, FOV, in-game and quick menus, FSR 4, ultrawide, cheats and free camera,
  multiplayer beta and the original launcher. Its full documentation is in
  [docs/ORIGINAL-PORT-README.md](docs/ORIGINAL-PORT-README.md).
- **BlackPope215** ([fork](https://github.com/BlackPope215/killzone-shadowfall-pc)) and
  **Arsh Kumar Singh**: the geometry-shader stream-out work and CPU speed fixes OWL took in.
- **Felipe Prado**: [gow3_pc / SpartanPort](https://github.com/FelipePrado0/SpartanPort), the base
  of Lesca's port.
- **Supermedo** and **deadinside28**: [bloodborne_pc](https://github.com/deadinside28/bloodborne_pc),
  the original native port technique, and [uncharted_pc](https://github.com/Supermedo/uncharted_pc).
- **Mevlock**: [uncharted_pc](https://github.com/Mevlock/uncharted_pc-dev), the first-run shader
  warm-up from the player's own game files that OWL's is adapted from (GPL-2.0-or-later).
- **HayatoG**: [iss_pc](https://github.com/HayatoG/iss_pc) (shader permutation and cache fixes,
  driver pipeline cache, texture LOD bias).
- **shadPS4 team**: the [shadPS4](https://github.com/shadps4-emu/shadPS4) video core.
- **clearfeather**, **pearlxcore** ([KillzoneShadowFall-PC](https://github.com/pearlxcore/KillzoneShadowFall-PC))
  and **Marakesch** (the private multiplayer prototype): contributions to Lesca's port.
- **AMD** FidelityFX FSR 3.1 ([FSR-Vulkan](https://github.com/FireBurn/FSR-Vulkan)) and FSR 4
  ([FireBurn/Q2RTX](https://github.com/FireBurn/Q2RTX), MIT), **NVIDIA** DLSS and Reflex
  ([DLSS SDK](https://github.com/NVIDIA/DLSS); NVIDIA's licence is in `licenses\`), **Intel** XeSS
  super resolution ([XeSS SDK](https://github.com/intel/xess): Intel's `libxess.dll`, shipped
  unmodified under the Intel Simplified Software License, in `licenses\LICENSE-XeSS.txt` with its
  third-party notices; OWL is not endorsed by Intel),
  **Real-ESRGAN** (BSD-3-Clause) and **texconv** / DirectXTex (MIT), downloaded by the launcher
  when you build a texture pack.

## License

GNU GPL v2 or later ([LICENSE](LICENSE)), like the port it is based on. Third-party components keep
their own licences. Killzone Shadow Fall itself is not covered: it belongs to Sony Interactive
Entertainment, and you need your own copy.
