> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall: the **US version 01.81 (CUSA00190)** is the one I test with. Other regions are welcome to try, but I can't test them.
>
> OWL is free software under the **GNU GPL v2 or later**, like Lesca's port it is built on. All original credits stay.

## OWL 1.4.1

**En español:** [notas de la versión 1.4.1](https://github.com/buser2/killzone-shadowfall-owl/blob/main/docs/release-notes/OWL-1.4.1.es.md)

Hi, Buser here. A small update to 1.4.0 with two fixes. At 4K with **Full resolution (DLAA)**, a band of lights was missing in some rooms: fixed. And FSR 4 now comes in every download, so it also works when you start the game from Steam.

How I tested, as in 1.4:
- **Measured (my PC)**: GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11.
- **Measured (Linux PC)**: Bazzite, Radeon RX 9070 XT (Mesa), Ryzen 7 5800X3D.
- **Not tested**: nobody has tried it yet. The list is below.

---

## 🎨 What changed

| What changed | Why | Who it helps |
|---|---|---|
| **At 4K with Full resolution (DLAA), the lights in the lower part of the screen are back.** No more hard line across the middle of the picture with a darker lower half. | The game decides which lights reach each small square of the screen using a depth map that only fits a 1080p picture. Above 1080p it read past the end of that map and dropped most lights below about the middle of the screen. OWL now gives each part of the screen the right part of the map. | Everyone who plays with **Full resolution** above 1080p: 4K, and also 1440p and 1800p, where the same thing happened lower on the screen and showed less. |
| **Nothing changes at 1080p and below.** | At 1080p the map fits, so OWL leaves the game's own result alone. | Players at 1080p, and at 4K with **Native (1080p scene)**, **Quality**, **Balanced**, **Performance** or **Ultra performance**: these draw the 3D scene at 1080p or less, so they never had the line. |
| **FSR 4 is in every download, so it also works when the game starts without the launcher** (from a Steam tile, from RecompLauncher, or with `--play`). If FSR 4 still cannot start, the game now says so on screen. | Until now the download carried only part of FSR 4's files; the launcher fetched the rest (about 30 MB) when you pressed its **Download** button. A game started another way had no FSR 4 and quietly used FSR 3.1 instead. Now all 189 files ship, each checked against its SHA-256 when the download is made. If FSR 4 cannot start anyway (a file deleted, a card that cannot run it), a message in the lower right corner says so for 10 seconds and names what the game uses instead. | Everyone who picks FSR 4, above all on Linux and the Steam Deck, where starting from Steam is common. The launcher's **FSR 4 files** row now simply says **Installed**; its **Download** button stays there to fetch a file that went missing. The download is about 9 MB bigger. The Steam Deck profile keeps FSR 1 as before; the FSR 4 files are there only if you pick FSR 4 yourself. |

**Measured (my PC)**, the foggy hall in chapter 3 (section 4) at 4K with DLAA: the line is gone, and the pillar, racks and hologram below it are lit again. The cost is too small to measure (9–11 ms of graphics card time per frame with and without the fix). I also compared chapters 4, 8 and 9, the prologue rooftop, and 1080p, 1440p, 1800p and ultrawide pictures with and without the fix: no other change.

**Measured (Linux PC)**, the same spot at 4K with Full resolution: the line is gone there too, with no new warnings and no cost.

**If you stay on 1.4.0 for now:** at 4K, choose **Native (1080p scene)** or any upscaler quality mode, and the line does not appear.

## ⬆️ Updating

- **On Windows:** use the launcher's update button, or download the zip below and **extract it over your OWL folder**. Your settings, saves and texture packs (the `user` folder) are kept.
- **No new shader wait, not even on the first start after the update.** The fix changes one shader. OWL rebuilds it on the **Preparing shaders** screen you already see before the game starts, so the level loads as smoothly as before. **Measured (my PC)**, 1.4.1 started on a 1.4.0 shader cache: the shader was rebuilt in 0.01 s on that screen, all 18,910 pipelines were preloaded, and while playing there were 0 waits for a shader and 0 skipped draws (the same update without this step: 1 wait while the level loaded). The second start was the same. A fresh install prepares its shaders exactly as 1.4.0 does.
- **Want to go back to 1.4.0?** Open **Advanced > Previous version**. OWL fetches `KillzoneShadowFall-OWL-1.4.0-windows.zip` (184,761,178 bytes) from the 1.4.0 release and checks that it is exactly the published file before it installs anything.
- **On Linux:** run the new package's `install.sh`. The old version is kept as `app.previous`, and `undo-update.sh` takes you back one step.

## 🚫 Not tested

Nobody has run these. If you do, tell me how it went.

- **Any AMD or Intel graphics card under Windows**, and NVIDIA or Intel cards under Linux.
- **8K**: the launcher has no 8K choice.
- **The Steam Deck**: it never draws above 1080p, so this fix does nothing there.
- **Changing the quality mode in the game's menu while playing** with this fix (Full resolution needs a restart anyway).
- **Going back to 1.4.0 from 1.4.1** with **Advanced > Previous version**.
- **FSR 4 from the files in the download on an AMD card under Windows.** On the Linux PC it is measured; on Windows only the files and the launcher's **Installed** row are checked.
- **The FSR 4 message on a card that cannot run FSR 4** (it needs INT8 support). The message for missing files is checked on my PC.

## ❤️ Thank you

- **Lesca**, for the Killzone Shadow Fall PC port that OWL is built on, the **shadPS4 team** for the video core, and everyone named in the 1.4.0 notes and the README.
- **Claude** (Anthropic), through Claude Code, for code, fixes and documentation under my direction.
- **Everyone who tested, commented, shared a log or just said thanks.**

Good hunting. 🦉
— Buser

---

### Third-party files
The zip holds NVIDIA's DLSS files (`nvngx_dlss.dll`, `nvngx_dlssg.dll`) and Intel's XeSS file (`libxess.dll`) in `bin`, and AMD's FSR 4 model files (MIT licence) in `fsr4_shaders`.
These upscaler libraries are separate third-party files under their own licences; you can delete them.
The licences of all third-party files are in the `licenses` folder, with a list in `licenses\THIRD-PARTY-NOTICES.md`.

### Downloads and virus scan
| File | For | Size | SHA-256 |
|---|---|---|---|
| `KillzoneShadowFall-OWL-1.4.1-windows.zip` | Windows | 193,659,126 bytes | `0cc949e31afaf8a1d328c143cbcf35761b36024ff6fbdc7de94cbe5daebf2541` |
| `KillzoneShadowFall-OWL-1.4.1-linux-x86_64.tar.gz` | Linux and Steam Deck (`install.sh`) | 120,001,020 bytes | `432d3d17b77cf2fcc17f3e9e598da35ae9f19a81fbb5ae98a64993a28ca933a4` |
| `KillzoneShadowFall-OWL-1.4.1-linux-x86_64.AppImage` | RecompLauncher on Linux | 101,730,808 bytes | `e4c26a2ec4ed947e56209b3eb165618081ae6d1726e7a64d031c6a0bad212aa8` |
| `KillzoneShadowFall-Deck-1.4.1-deck.tar.gz` | Steam Deck folder (run `kzsf.sh`) | 88,810,461 bytes | `c6356c7626cd3e69aaedf66de80b95d570b22db5eaddc95e0853bdc0114c4e74` |

VirusTotal: [the Windows zip, 0 of 51 engines flagged it](https://www.virustotal.com/gui/file/0cc949e31afaf8a1d328c143cbcf35761b36024ff6fbdc7de94cbe5daebf2541). Also scanned: [the AppImage, 0 of 53](https://www.virustotal.com/gui/file/e4c26a2ec4ed947e56209b3eb165618081ae6d1726e7a64d031c6a0bad212aa8), [the Linux package, 0 of 54](https://www.virustotal.com/gui/file/432d3d17b77cf2fcc17f3e9e598da35ae9f19a81fbb5ae98a64993a28ca933a4) and [the Steam Deck archive, 0 of 51](https://www.virustotal.com/gui/file/c6356c7626cd3e69aaedf66de80b95d570b22db5eaddc95e0853bdc0114c4e74).
