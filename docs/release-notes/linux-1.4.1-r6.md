**No game files are included.** You need your own dump of Killzone Shadow Fall, version **01.81**.
Tested with the US copy, **CUSA00190** (recommended), and the European one, **CUSA00002**; other regions are untested.

Killzone Shadow Fall as a native Linux program, in one file. No Proton, no emulator to set up.

### Start
    chmod +x KillzoneShadowFall-1.4.1-r6-x86_64.AppImage
    ./KillzoneShadowFall-1.4.1-r6-x86_64.AppImage /path/to/your/game/folder

The first start picks the resolution, upscaler and quality for your screen and graphics card, and prepares the shaders
(about a minute, once). **Start + Select** opens the settings in the game.

### In it
- FSR 4.1 (default on Radeon RX 9000), FSR 4 and FSR 3.1, frame generation.
- Ultrawide: 2560x1080, 3440x1440, 3840x1600, 5120x1440.
- Frame rate limits up to 120 and beyond, at the game's normal speed.
- Setup file for RecompLauncher: it asks for your game folder, the rest is optional.
- Map packs, skins and the Insurgent Pack that lie in the game folder are found without any setting.
- New in r6: Discord status is off and its switch is gone, the overlay and ReShade guides open from this repository, and
  "Previous version" (OWL's Windows downloads) is no longer offered. Nothing in the game itself changed.
- Since r5, bug reports and shader lists go to this repository's issues page, and the launcher, logs and reports name
  this build.

### Needs
A 64-bit Linux with glibc 2.39 or newer (Fedora 40+, Ubuntu 24.04+, Debian 13, Bazzite, SteamOS 3.7) and a Vulkan 1.3
driver.

### Tested
Only on one PC: Radeon RX 9070 XT (Mesa 26.3), Ryzen 7 5800X, Fedora 45. Not tested: NVIDIA and Intel cards, older
Radeons, the Steam Deck. Online multiplayer and co-op are not part of this; matches against bots work.

### Known
- With two controllers connected, the game listens to the first one only.
- The AI texture pack tools are not in this package.

### Credits and licences
This is a small fork of [Killzone Shadow Fall OWL](https://github.com/buser2/killzone-shadowfall-owl) by Buser, which is built
on [Lesca's port](https://github.com/lesca-191204/killzone-shadowfall-pc) and shadPS4. Everyone else is in
[CREDITS.md](https://github.com/Mcm190/KillZoneRecomp/blob/main/CREDITS.md), which is in the package too, with every licence
text. The port is GPL-2.0-or-later; with the included fsr4-vk library (GPL-3.0) the package as a whole is under the GPL,
version 3. The source is this repository at the release's tag.
