# ReShade with OWL: a safe start

ReShade adds post-processing effects (sharpening, colour, ambient occlusion and more) on top of the game.
It is a separate program made by other people. OWL does not include it or any of its effect files. This page
only explains how to use it with OWL. Get ReShade and its effects from their own websites.

How to install it for Vulkan, and how to remove it, is in [OVERLAYS.md](OVERLAYS.md#reshade). In short: run
the ReShade installer on **`bin\KillzoneShadowFall.exe`** (not the launcher) and choose **Vulkan**.

## Before you start

- **Turn frame generation off** (**Graphics → Frame generation → Off**). Frame generation and ReShade both
  work on the finished picture, and nobody has checked yet how they get along in OWL: effects may flicker,
  skip frames or show twice, and some combinations may make the game close. Use ReShade or frame generation,
  not both.
- **Keep one sharpener.** OWL has its own sharpening (RCAS, in **Graphics**). Use it or a ReShade sharpener,
  not both: two sharpeners make edges look crunchy and halo.
- **ReShade's menu opens with Home.** OWL's own overlay opens with Insert, so they do not clash.

## Where to get effects (links only)

| Effects | Where | Notes |
|---|---|---|
| ReShade itself | [reshade.me](https://reshade.me) | Free, open source (BSD-3-Clause licence). |
| iMMERSE (free part: Launchpad, MXAO, Sharpen) | Pick it in the ReShade installer's effect list | Installed by ReShade's own installer; nothing to copy by hand. |
| qUINT | Its author's GitHub page | The author keeps all rights. Download it yourself; OWL never ships it. |
| RTGI, iMMERSE Pro | The author's Patreon (paid) | Your own choice. Heavy, and not part of the safe start below. |

Check each effect's licence page yourself before you share a preset that uses it.

## A safe starting preset

These are values to type into ReShade's menu, not files. Start here, then change one thing at a time.

1. **Sharpening:** OWL's RCAS on, ReShade sharpeners off. Or the other way round, never both.
2. **Colour:** a vibrance effect at **+0.10 to +0.15**. No LUT (colour lookup) files at first.
3. **Ambient occlusion (iMMERSE MXAO):** only if your upscaling quality is **Full resolution** (see the
   depth notes below). Intensity about **0.5**, a small radius, and check the depth view first.
4. **No reflections (SSR) and no global illumination (GI, RTGI)** in the starting preset. They need good
   depth and cost the most frames. Try them later, at your own risk.
5. When you are happy, tick **Performance mode** at the bottom of ReShade's menu. It runs faster and stops
   accidental changes.

## Depth effects: what to expect

Effects that use the game's depth (ambient occlusion, depth of field, some fog and SSR) need ReShade to find
the right depth picture. With OWL that is not always easy:

- **Upscalers change the size.** With DLSS, FSR or XeSS on any mode except **Full resolution**, the game's 3D
  scene is smaller than what you see. ReShade looks for a depth picture of the screen's size, so it may find
  none, or the wrong one, and depth effects then sit in the wrong place or do nothing. **Full resolution**
  (or Native with no upscaler) avoids this. Newer ReShade versions let you set the depth size by hand in the
  Generic Depth add-on: worth a try.
- **The HUD is part of the picture.** OWL draws the HUD into the frame before ReShade sees it, so ambient
  occlusion, depth of field and reflections can also land on the HUD. Use the effect's UI mask if it has one.
- **Depth looks upside down or inverted?** Open the depth set-up effect (DisplayDepth) and try the
  **reversed depth** option (`RESHADE_DEPTH_INPUT_IS_REVERSED`) and the **upside down** option until near
  things look dark and far things light (or the other way, as the effect explains).

None of this has been tested on every graphics card yet. If you find settings that work, tell us on the OWL
GitHub page.

## Switching ReShade off

- **For one session:** in the launcher, **Graphics → Compatibility → Turn off overlays**, then Play. ReShade
  (and every other overlay) stays out of the game. Turn it off again to get ReShade back.
- **In the game:** ReShade's menu has a toggle key for all effects (set it under **Settings**), and each effect
  can be unticked.
- **For good:** run the ReShade installer again on `bin\KillzoneShadowFall.exe` and choose **Uninstall**. If the
  game still behaves as if ReShade were there, see the leftover note in [OVERLAYS.md](OVERLAYS.md#reshade).

## If the screen goes black or the game closes

1. Turn on **Turn off overlays** (above) and press Play.
2. If the game works now, ReShade (or another overlay) was the cause. Remove effects one at a time, starting
   with the heaviest, and try again.
3. Still broken with overlays off? Then it is something else: use the launcher's **Help & setup** page and
   **Create support file**, and report it with that file.
