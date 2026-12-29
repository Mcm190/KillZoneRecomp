# Killzone Shadow Fall OWL for Linux

The game runs natively on Linux (no Wine, no Proton). You need **your own copy of the game, version 01.81**
(the folder that holds `eboot.bin`); OWL ships no game files and never changes yours.

**Tested by us on one PC only:** Bazzite, Radeon RX 9070 XT (Mesa 26.3), Ryzen 7 5800X3D, a 4K TV.
Everything else on this page that we could not test is listed under *Not tested*.

**What your PC needs**

- A 64-bit Intel or AMD processor and a graphics card with a Vulkan 1.3 driver.
- A recent Linux: SteamOS 3.7, Bazzite, Fedora 40, Ubuntu 24.04, Debian 13, or newer (`VERSION.txt` names the
  exact library versions). `install.sh` checks this for you and changes nothing if the game cannot start.
- A web browser for the settings (the launcher is a page in your browser).

---

## Install

No administrator password is asked for, and nothing outside your home folder is touched.

1. **Unpack** the file you downloaded: in the file manager, right-click
   `KillzoneShadowFall-OWL-…-linux-x86_64.tar.gz` and choose **Extract → Extract archive here**.
2. Open the new folder and **double-click `install.sh`**. If it asks, choose **Execute** (or **Run**).
3. A window says *Installed* and where. That is all.

If the double-click opens a text editor instead, close it, then right-click `install.sh` → **Run in Konsole**.
Or open a terminal and type this one line (press Tab after `OWL-` to complete the name):

    bash ~/Downloads/KillzoneShadowFall-OWL-*/install.sh

What it does: copies the program to `~/Games/KillzoneShadowFall-OWL`, adds **Killzone Shadow Fall OWL** to your
application menu (Games) and puts the same icon on your Desktop. You can delete the downloaded file and the
unpacked folder afterwards.

## First start (Desktop Mode)

On a Steam Deck or a Bazzite console, switch to **Desktop Mode** for this once (Steam button → Power → Switch to
Desktop).

1. Open **Killzone Shadow Fall OWL** (application menu → Games, or the Desktop icon).
   The launcher opens as a page in your web browser. Leave that tab open while you use it.
2. Press the game-folder button and choose the folder of your game (the one with `eboot.bin`).
3. Press **PLAY**. The very first start prepares the game's shaders before the menu: about 3 minutes on a Steam
   Deck, roughly a minute or two on a desktop PC with a fast processor. Later starts skip that part (a few
   seconds).

## Steam and Game Mode

Game Mode has no web browser, so the launcher cannot show there. Steam starts the game directly instead, with the
settings you saved.

**Add to Steam cannot be done from Game Mode.** Game Mode has no browser for the launcher, and its Steam is always
open (close it and Game Mode starts it again at once). Do it once in Desktop Mode, as below; after that the tile
starts the game in Game Mode.

1. **Close Steam completely:** in Desktop Mode, the Steam window's menu **Steam → Exit**. (Steam rewrites its
   game list when it closes, so adding a game while it runs would be lost. OWL refuses while Steam is open.)
2. In the launcher: **Advanced → Launcher → Add to Steam → Add.** OWL saves a copy of your Steam game list first
   (`shortcuts.vdf.owl-before`, beside the list itself).
3. Start Steam, or double-click **Return to Gaming Mode**. **Killzone Shadow Fall** is under
   *Library → Non-Steam*, with its pictures.

Do not force a Proton version on that tile: this is a Linux program.

| | Desktop Mode | Game Mode (Steam tile) |
|---|---|---|
| What starts | the launcher page in your browser, then the game when you press PLAY | the game directly (`kzsf.sh --play`) |
| Choose the game folder, texture packs, "Check my setup", support file, Add to Steam | yes | no: do these in Desktop Mode |
| Graphics and control settings | the launcher, or the in-game menu | the in-game menu: **R3 + L2** on a pad, **Insert** on a keyboard, or Options → the OWL tab |
| HDR | depends on your desktop | yes (Game Mode's own display) |
| Controllers | Steam may keep the pad to itself while it runs: start the game from Steam | yes, with the **OWL:** controller templates |

If the Steam tile starts and closes at once, the game folder is not set yet: do *First start* in Desktop Mode.

## Where your files are

Everything is in one folder, `~/Games/KillzoneShadowFall-OWL`:

| Folder or file | What it is |
|---|---|
| `app/` | the program. An update replaces it. |
| `app.previous/` | the program before the last update (see *Undo*). |
| `user/` | **everything that is yours.** Install, update and undo never touch it. |
| `user/ps4/savedata/` | your saves (`user/ps4/savedata_backups/`: OWL's own backups of them) |
| `user/settings.ini`, `user/launcher.json` | your settings |
| `user/ps4/cache/` | the shader cache (it can grow to a few GB; deleting it only costs a slower next start) |
| `user/logs/` | one folder per game start, named by date and time, with `game.log` and `errors.log` |
| `user/launcher.log` | what the launcher itself wrote |
| `user/texpack/` | AI texture packs you built |
| `user/ps4/screenshots/` | screenshots |

Saves are the same files as on Windows: copy `user/ps4/savedata` between PCs to move a save.

## Update

There is no automatic update on Linux. To update:

1. Close the game and the launcher's browser tab.
2. Download the new archive, unpack it, and **double-click its `install.sh`**, exactly as for the install.
3. The window says *Updated: OWL old → new*.

Your `user/` folder is not touched. The version you had is kept as `app.previous/`. The menu entry, the Desktop icon
and the Steam tile keep working: they point at the same folder.

## Undo

**Undo an update** (go back to the version you had): open `~/Games/KillzoneShadowFall-OWL` and double-click
**`undo-update.sh`**. The two versions swap places, so a second double-click goes forward again. One step back is
kept, not more. Terminal line: `bash ~/Games/KillzoneShadowFall-OWL/undo-update.sh`

**Remove OWL:** open `~/Games/KillzoneShadowFall-OWL` and double-click **`uninstall.sh`**. It asks whether to delete
your saves and settings too; **No** keeps the `user/` folder. It removes the program, the menu entry, the Desktop
icon and OWL's controller templates in Steam. Terminal line: `bash ~/Games/KillzoneShadowFall-OWL/uninstall.sh`

**Remove the Steam tile:** in Steam, right-click **Killzone Shadow Fall** → Manage → *Remove non-Steam game from your
library*.

**Put Steam's game list back** as it was before OWL's first change (only if a tile went missing): close Steam, open
`~/.local/share/Steam/userdata/<your number>/config`, rename `shortcuts.vdf` to `shortcuts.vdf.bad`, rename
`shortcuts.vdf.owl-before` to `shortcuts.vdf`, start Steam.

**Undo a setting that broke the picture:** delete `user/settings.ini` (the game starts with its defaults).

## Something is wrong: send us the logs

1. In Desktop Mode open the launcher → **Check my setup** → **Create support file**.
2. It shows what goes in, then writes **one zip** to your Desktop (`OWL-support-<date>.zip`) and opens that folder.
   It is made on your PC only; nothing is uploaded. It holds logs, settings and facts about your PC and game files,
   with your user name and addresses removed. It never holds saves, screenshots or game files.
3. Attach the zip to your report on GitHub and say what you did and what happened.

If the launcher itself does not open: send the newest folder in `~/Games/KillzoneShadowFall-OWL/user/logs/` and the
file `user/launcher.log`.

## Different from the Windows version

- **DLSS and XeSS are Windows-only** (NVIDIA's and Intel's Windows libraries). On Linux use FSR 4 or FSR 3.1; the
  launcher shows the others greyed, with the reason.
- **FSR 4.1.2 needs the Windows build**, run through Proton (AMD ships it as Windows libraries). OWL's own FSR 4
  works in this Linux build.
- **On a Steam Deck, FSR 3.1 and frame generation stay off.** The Deck profile (720p with FSR 1, 30 FPS) is applied
  on the first start. In our one test FSR 3.1 ran slower on a Deck than the profile, and frame generation was never
  run on one. *Check my setup* says so if you turn them on, with a button that goes back to the profile's picture.
  The *Auto* graphics preset and the 60-second test give the same profile on a Deck. Only a Steam Deck itself (LCD
  or OLED) is taken for one: another Valve machine is set up like any PC.
- **The launcher is a page in your web browser**, not a window of its own, and it does not update itself.
- **The first visit to a level builds a few shaders**, as on Windows. Earlier test packages froze for seconds
  there (measured: about 3.4 s in all at the start of chapter 5, against 0.2 s on Windows), because part of the
  shader list OWL ships, which was recorded on Windows, did not match on Linux. That is fixed: the same start of
  chapter 5 now has 203 to 245 ms of slow frames (3 runs, RX 9070 XT; before 3,432 to 3,471 ms). With frame
  generation on, that level start still builds about a hundred shaders the list does not hold yet (107 short
  waits, 0.82 s in all, 2 runs). Later visits to the same place are smooth.
- **AI texture packs** are built with OWL's own newer upscaler on Linux (faster on Radeon RX 9000 cards); Windows
  uses the 2022 release. The pictures are very close (measured on 36 textures: 45 to 51 dB on
  average, lowest 37.7 dB; not compared side by side). A pack built on Windows loads on Linux.
- **Anti-Lag 2** on AMD cards is part of the Mesa driver: no extra layer is needed. Measured on the one RX 9070 XT
  (Mesa 26.3.2, 2 runs, with and without frame generation): the game log shows it on and the driver holding the
  game before it reads input (16.32 ms per frame at a 60 FPS limit). Not measured: how much input delay that
  saves. Reflex is NVIDIA-only.
- **HDR** works in Game Mode. From a desktop session it depends on the desktop.
- **Keyboard keys for the free camera (F8, F9, F10)** reach the game only when its window has the focus: start it
  from Steam.
- **Controllers while Steam is open:** Steam can keep the pad to itself, so a game started from the desktop may see
  no pad. Start it from its Steam tile and pick an **OWL:** template.
- **A DualSense on a USB cable is also a sound device.** Linux can switch the sound output to it when you plug it
  in (it did on our test PC): if the game is silent, choose your TV or headset again in the system's sound settings.

## Not tested

We say so rather than guess:

- **Steam Deck by hand.** A Steam Deck LCD ran it on 2026-12-27, driven over the network: install, the Deck profile
  (720p with FSR 1, 30 FPS), Add to Steam, the tile in Game Mode and a level at 30 FPS. Nobody held it: its buttons,
  the sound, battery life and the launcher page in Desktop Mode were not tried.
- **NVIDIA and Intel graphics cards** on Linux. On NVIDIA, the Windows build under Proton is the safer choice.
- **Other Linux systems** than Bazzite (Ubuntu, Fedora, Debian, SteamOS desktop, GNOME desktops).
- **DualSense over Bluetooth**, and how the adaptive triggers and rumble *feel* (the game accepts them over USB).
- **Add to Steam pressed in the launcher on a real Steam** (its code is tested on copies of a Steam folder).
- **Anything a person clicks:** our tests ran without one. The launcher page was fetched and driven by a script,
  not opened in a browser; the folder picker window (KDE's or GNOME's own) was never clicked; `install.sh`,
  `undo-update.sh` and `uninstall.sh` were run from a terminal, not double-clicked, so the small windows they show
  were not seen.

## Check the download

Beside the archive there is a small file ending in `.sha256`. With both in your Downloads folder, this line says
`OK` when the download is complete and unchanged:

    cd ~/Downloads && sha256sum -c KillzoneShadowFall-OWL-*-linux-x86_64.tar.gz.sha256

`VERSION.txt` in the folder says which build this is.
