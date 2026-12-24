# ReShade, Special K, RivaTuner and other overlays with OWL

OWL draws Killzone Shadow Fall with **Vulkan**, not DirectX. Programs that hook into games have to use
their Vulkan mode, or they do nothing, or they get in the way. Everything below is done with clicks; you
never need a command window.

The launcher's **Help & setup** page (**Check my setup** in the classic view) has a check called **Overlays and recorders**. It lists the programs
it finds that load themselves into every Vulkan game: RivaTuner / MSI Afterburner, Overwolf, Mirillis
Action!, Bandicam, Fraps and ReShade. Open it first if the game closes at the start or stays black.

## Quick fix when the screen stays black or the game closes at once

1. In the launcher, click **Graphics**, scroll down to **Compatibility** and turn on **Turn off overlays**.
2. Press **Play**.

This keeps every overlay out of the game, for the game only. It also turns off a ReShade you installed on
purpose, so turn it off again once you know the cause.

## ReShade

ReShade works with OWL if you install it **for Vulkan**:

1. Download ReShade from its website (reshade.me) and start the installer.
2. When it asks for the game, click **Browse** and pick **`KillzoneShadowFall.exe` in the `bin` folder of
   OWL**, not the launcher (`Killzone Shadow Fall OWL.exe`). The launcher's **Advanced** page has an
   **Open bin folder** button that shows you where it is.
3. When it asks for the rendering API, choose **Vulkan**. Do not pick DirectX: the game never uses it.
4. Pick the effects you want and finish the installer.
5. Start the game from the OWL launcher. Press **Home** in the game to open ReShade's menu.

Things to know:

- **Start small.** No ReShade presets made for Killzone Shadow Fall exist yet. A light sharpen or colour
  effect is a good start. Add heavier effects one at a time, so you know which one costs frames.
- **Effects that need depth** (ambient occlusion, depth of field, some fog effects) may not line up with
  the picture when an upscaler (DLSS, FSR, XeSS) is on. Set the render resolution to native, or skip those
  effects.
- **Frame generation:** if the game closes or stutters with ReShade and frame generation together, turn
  frame generation off in **Graphics**.
- **OWL's own overlay** opens with **Insert**. ReShade uses **Home**, so the two do not clash.
- **Safe settings, depth effects and how to switch it off:** see [RESHADE.md](RESHADE.md).

### Removing ReShade, and the leftover it can leave

ReShade adds a Vulkan entry to Windows called `VK_LAYER_reshade`. An uninstall can leave that entry behind.
An old copy then keeps loading into every Vulkan game, even after you have deleted its files.

To remove it properly:

1. Start the ReShade installer again.
2. Pick the same `bin\KillzoneShadowFall.exe`.
3. Choose **Uninstall**.

If you no longer have the installer, or the leftover stays, turn on **Turn off overlays** (above). It
keeps the old entry out of the game without changing anything in Windows.

**Intel Arc and issue #14.** A player with an Intel Arc graphics chip had a black screen, and their log
showed a leftover `VK_LAYER_reshade`. That is why **Turn off overlays** exists. In a later run with
**Turn off overlays** on, no overlay was loaded and the screen was still black. So on that PC the
leftover was not the whole story. The Intel Arc black screen is still being looked into. If you have it,
please add your `game.log` (launcher **Logs** button) to issue #14.

## RivaTuner Statistics Server (RTSS) and MSI Afterburner

RivaTuner's on-screen display and frame limiter load into the game through Vulkan as well.

- **Use OWL's frame limit instead of RivaTuner's.** Set it in **Display**. OWL paces frames itself, and
  two limiters fighting each other cause uneven frame times. If you keep RivaTuner open, set its frame
  limit to 0 (off) for this game.
- **FPS counter:** OWL's overlay (**Insert**) has one, so you may not need RivaTuner's.
- **If the game closes at the start or stays black** while RivaTuner is running:
  1. Open RivaTuner and click **Add** (the **+** button at the bottom left).
  2. Pick `bin\KillzoneShadowFall.exe` in the OWL folder.
  3. Set **Application detection level** to **None** for that profile.
  If you would rather not change RivaTuner, close it before you play, or use **Turn off overlays**.

## Special K

Special K is made mostly for DirectX games, and OWL has **not been tested with it**. If you try it and the
game closes or stays black, remove it (or use **Turn off overlays**) before you report a problem. Please
mention in a report that Special K was installed.

## Recorders and other overlays (Overwolf, Bandicam, Mirillis Action!, Fraps)

These also load into Vulkan games and sometimes cause a crash or a black screen. Close them, or turn their
in-game overlay off in their own settings, then try again. Windows' own **Game Bar** (Win + G) records
without loading into the game.

The Steam and Discord overlays are not on the launcher's list; if you suspect one, close it; **Turn off overlays**
keeps out the ones that load as Vulkan layers.

## Reporting a problem with an overlay

Tell us which overlay programs are installed, even the ones you think are off. Then attach `game.log` and
`errors.log` from the launcher's **Logs** button. The log's line "Vulkan layers on this PC" lists
everything that was loaded into the game.
