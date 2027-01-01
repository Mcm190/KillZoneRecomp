# Killzone Shadow Fall for Linux 

Killzone Shadow Fall (PS4) as a native Linux program, in one file. No Wine, no Proton, no emulator to set up: point it at
your own copy of the game and play, at up to 4K, 120 FPS or ultrawide.

![Vekta City in 21:9](docs/images/linux/ultrawide-vekta-city.jpg)

> [!IMPORTANT]
> **No game files are here or in the downloads, and none are ever fetched.** You need your own copy of the game, dumped from
> your own PS4. This project has nothing to do with Sony Interactive Entertainment or Guerrilla Games.

## Play

1. Download the AppImage from [Releases](../../releases/latest).
2. Make it executable and give it your game folder:

       chmod +x KillzoneShadowFall-*.AppImage
       ./KillzoneShadowFall-*.AppImage "/path/to/your/game"

That is all. It remembers the folder, picks the resolution, upscaler and quality for your screen and graphics card, and
prepares the shaders once, which takes about a minute. After that, `--play` starts the game straight away, and no argument
opens the launcher with all the settings.

The folder can be the game, its update, or the one that holds both. Settings, saves and the shader cache are in
`~/.local/share/killzone-shadowfall`, or in a `data` folder beside the AppImage if you make one.

**With [RecompLauncher](https://recomplauncher.com):** Easy Setup asks for your game folder, and Play starts the game. The
settings are on the game's page there as well.

## Which copy of the game

Version **01.81** is needed: a game folder with the update already in it, or the game and its update folder.

| Game ID | Region | Version | What was tested |
| --- | --- | --- | --- |
| **CUSA00190** | US | 01.81, update merged in | Recommended. Campaign in English, Elite Mode, map packs against bots, skins |
| **CUSA00002** | Europe | 01.81, as a separate update folder | The start of all ten chapters. The campaign files of this copy were damaged in every language but Russian |

CUSA00191, CUSA00085 and CUSA00008 are accepted too, but nobody has tested them with this build. The ID is in the folder's
`sce_sys/param.sfo` and usually in its name.

Map packs, skins and the Insurgent Pack that lie in the game folder are used as they are. If a language of your copy is
damaged, one that is whole stands in for it; `python3 scripts/language_files.py <game folder>` says which are whole.

## What you need

- 64-bit Linux with glibc 2.39 or newer: Fedora 40+, Ubuntu 24.04+, Debian 13, Bazzite, SteamOS 3.7.
- A graphics card with a Vulkan 1.3 driver, and 16 GB of RAM.

Tested on one PC: Radeon RX 9070 XT (Mesa 26.3), Ryzen 7 5800X, Fedora 45. NVIDIA and Intel cards, older Radeons and the
Steam Deck have not been tried with this build. Reports are welcome.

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

## FSR

| Graphics card | Default |
| --- | --- |
| Radeon RX 9000 | FSR 4.1, included; if it cannot start, the FSR 4 built into the game |
| Others | FSR 3.1 |

FSR 4.1 is [fsr4-vk](https://github.com/Astyyyyy/fsr4-vk)'s library for Vulkan with AMD's MIT-licensed model. Who has another
build of `amd_fidelityfx_upscaler_vk.so` can use that instead: **Graphics > FSR 4.1 library** in the launcher, the optional
row in RecompLauncher, or `--fsr4=/path/to/amd_fidelityfx_upscaler_vk.so`.

## Also in it

- Frame generation, SMAA, sharpening, picture adjustments and a colour-blind filter.
- Photo mode (F8) with a free camera.
- Mouse aiming without the turn smoothing, keys and buttons you can change in the game.
- Button icons for PlayStation, Xbox, Nintendo and keyboard; gyro and adaptive triggers on a DualSense.
- Trophies with their pop-ups.
- Matches against bots, offline. Co-op and OWL's experimental private multiplayer are untested here.

## Known issues

- With two controllers connected, the game listens to the first one only.
- Effects can appear a moment late the first time you reach an area, while their shaders compile.
- DLSS and XeSS need Windows files, so they are not on Linux.
- HDR needs the game started from Steam (Game Mode).
- The tools for AI texture packs are not in the AppImage.

Something else? Open an [issue](../../issues) with your graphics card, what happened and where, and the newest folder from
`~/.local/share/killzone-shadowfall/logs`.

## Build it

    git clone --recursive https://github.com/Mcm190/KillZoneRecomp
    cd KillZoneRecomp
    OWL_PACKAGE_LABEL=1.4.1-local packaging/linux/container.sh

This needs podman or docker and nothing else; the AppImage is in `dist/`. The releases are built the same way by
[GitHub Actions](.github/workflows/release.yml).

## Credits

This port stands on other people's work. It is a fork of
**[Killzone Shadow Fall OWL](https://github.com/buser2/killzone-shadowfall-owl)** by **Buser**, which is built on
**[Lesca's PC port](https://github.com/lesca-191204/killzone-shadowfall-pc)** and the
**[shadPS4](https://github.com/shadps4-emu/shadPS4)** team's video core; most of the features above are theirs. Added here:
the AppImage, the RecompLauncher setup, FSR 4.1 on Linux, the settings on Start + Select, and the handling of game folders,
add-ons and damaged language files.

**[CREDITS.md](CREDITS.md) names everyone.** More on the insides: [OWL's README](docs/OWL-README.md) (measurements, the Steam
Deck profile, older known issues), its [changelog](CHANGELOG-OWL.md), and [Lesca's README](docs/ORIGINAL-PORT-README.md).

## Licence

GPL-2.0-or-later, see [LICENSE](LICENSE). The packages also hold fsr4-vk's library (GPL-3.0), so as a whole they are under the
GPL version 3. Killzone and Killzone Shadow Fall are trademarks of Sony Interactive Entertainment.
