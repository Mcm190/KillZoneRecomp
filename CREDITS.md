# Credits

This build for Linux is the work of many people. Almost all of it was done before this fork existed.

## The port

- **Buser**: [Killzone Shadow Fall OWL](https://github.com/buser2/killzone-shadowfall-owl), the fork this one is made from, and its launcher.
- **Lesca** (lesca-191204): the [Killzone Shadow Fall PC port](https://github.com/lesca-191204/killzone-shadowfall-pc)
  OWL is built on, and its Linux packaging.
- **Felipe Prado**: [gow3_pc / SpartanPort](https://github.com/FelipePrado0/SpartanPort), the base of Lesca's port; and
  **IFreemz** and the gow3 contributors.
- **Supermedo** and **deadinside28**: [bloodborne_pc](https://github.com/deadinside28/bloodborne_pc), the original native
  port technique, and [uncharted_pc](https://github.com/Supermedo/uncharted_pc).
- **Mevlock**: [uncharted_pc](https://github.com/Mevlock/uncharted_pc-dev), the shader warm-up from the player's own files.
- **HayatoG**: [iss_pc](https://github.com/HayatoG/iss_pc), shader and pipeline cache fixes.
- **BlackPope215** and **Arsh Kumar Singh**: the geometry-shader stream-out work and processor speed fixes.
- **clearfeather**, **pearlxcore** ([KillzoneShadowFall-PC](https://github.com/pearlxcore/KillzoneShadowFall-PC)) and
  **Marakesch** (the private multiplayer prototype): contributions to Lesca's port.

## Linux and the Steam Deck

- **locossaurorex**, **TheRhysWyrill**, **HilistonGit**, **darokk** and **deadcoalminer**: the forks the Linux and Steam
  Deck work of OWL builds on.
- **Mcm190**: this fork: the AppImage built in a container, the RecompLauncher setup, FSR 4.1 on Linux, the settings on
  Start + Select.
- **[RecompLauncher](https://recomplauncher.com)**: the launcher its manifest is written for.

## The graphics

- The **[shadPS4](https://github.com/shadps4-emu/shadPS4) team**: the video core (GPL-2.0-or-later). It holds code of the
  **yuzu**, **Citra**, **Dolphin**, **Skyline** and **DXVK** projects, named in those files, and of shadLauncher4.
- **fsr4-vk contributors** ([Astyyyyy/fsr4-vk](https://github.com/Astyyyyy/fsr4-vk), GPL-3.0): FSR 4.1.1 for Vulkan, the
  library `amd_fidelityfx_upscaler_vk.so` in this package.
- **AMD**: the FSR 4.1.1 model and shaders in that library and the FidelityFX SDK (MIT), FSR 3.1, FSR 4 and Anti-Lag 2.
- **FireBurn**: [FSR-Vulkan](https://github.com/FireBurn/FSR-Vulkan) and the FSR 4 work in
  [Q2RTX](https://github.com/FireBurn/Q2RTX) (MIT), the FSR 3.1 and FSR 4 built into the game.
- **SMAA**: Jorge Jimenez, Jose I. Echevarria, Belen Masia, Fernando Navarro and Diego Gutierrez.
- **NVIDIA** (DLSS, Reflex) and **Intel** (XeSS): used by the Windows build only. None of their files are in the Linux
  packages.

FSR, FidelityFX and Radeon are trademarks of Advanced Micro Devices, Inc. AMD, NVIDIA, Intel and Sony have not endorsed this
project.

## Libraries and tools

Dear ImGui (Omar Cornut), SDL (Sam Lantinga and contributors), FFmpeg, LibAtrac9 (Alex Barney), sirit, xbyak (MITSUNARI
Shigeo), magic_enum (Daniil Goncharov), miniz (Rich Geldreich and others), half (Christian Rau), TriggerEffectGenerator
(John "Nielk1" Klein), the Noto Sans and DejaVu fonts, Python, Pillow, iced-x86, PyInstaller; DirectXTex (Microsoft), Real-ESRGAN and ncnn
for the texture packs; and the Ubuntu packages in `app/lib`. Their licence texts are in the package's `licenses` folder.

## With help from

**Claude** (Anthropic), through Claude Code: code, fixes and documentation for OWL under Buser's direction, and for this
fork.

## The game

*Killzone Shadow Fall* was made by **Guerrilla Games** and belongs to **Sony Interactive Entertainment**. Nothing of it is
here or in any package: you need your own copy.

## Licence

This port is GPL-2.0-or-later ([LICENSE](LICENSE)). A package that holds the fsr4-vk library is, as a whole, distributed under
the GNU GPL version 3, which that licence allows; its source is this repository, and the exact source of the library is
named in `licenses/fsr4-vk/SOURCE.txt`.
