# OWL fork changelog

OWL, by Buser, is a fork of [lesca-191204/killzone-shadowfall-pc](https://github.com/lesca-191204/killzone-shadowfall-pc)
v0.8.1 (GPL-2.0). All original credits and the licence stay. No game files are included or needed
to build.

## OWL 1.4.1 (release date: not yet released)

Release entry, written on 2026-12-30 from the branches claude/141-4k-blocks (55400b9, 4174bb8) and
claude/141-release-prep on top of owl-1.4 `73dd022` (the 1.4.0 release). Where the numbers come from: the same Windows PC (GeForce RTX 4090, Ryzen 7 5800X3D,
32 GB RAM, Windows 11) and Linux PC (Bazzite, Radeon RX 9070 XT with Mesa, Ryzen 7 5800X3D) as 1.4.0.

Not tested: any AMD or Intel graphics card under Windows; NVIDIA or Intel cards on Linux; 8K output (the launcher
has no 8K choice); the Steam Deck (it never draws a 3D scene taller than 1080 rows, so the fix does nothing there);
a live change of the quality mode through the menu (the fix reads the sizes on every frame; "Full resolution"
needs a restart anyway); FSR 4 from the shipped files on an AMD card under Windows; the "cannot run FSR 4" message
on a card without INT8 support.

### Picture: lights missing in the lower part of the screen at 4K "Full resolution (DLAA)"

- **What was wrong**: the game sorts its lights into 64-pixel tiles of the screen and drops a light from a tile
  when a small depth map says the light is behind everything there. That map always has 16 rows, which matches a
  1080p scene. Above 1080 rows the light-tile mask (ps `ddeea567`, floor(W/64) x floor(H/64): 33 rows at 2160p,
  28 at 1800p, 22 at 1440p) read the map at its own row: the wrong part of the screen, and past the end of the map
  from row 16 down, where every depth-tested light was dropped. At a 3840x2160 scene row 16 starts at pixel 1047:
  a hard line across the picture and a darker lower half (seen in chapter 3, section 4, the foggy hall with the
  cylinder racks; on the RTX 4090 and the RX 9070 XT alike). 1800p and 1440p "Full resolution" had the same fault
  lower on the screen.
- **Fix**: a recompiler pass for that one shader (`light_tile_bounds_pass.cpp`, `light_tile_bounds.h`) reads the
  one or two map rows under each tile row and keeps the larger far depth, so it can only keep more lights, never
  fewer. It reads both images' sizes in the shader, so every scene size is covered. With 16 tile rows or fewer
  (every 1080p scene, and 4K Native / Quality / Performance, which draw at 1080p or less) it selects the original
  row: the game's own result. `GOW3_LIGHT_TILE_FIX=0` turns it off. Test: `light-tile-bounds-test`.
- **Measured (Windows, RTX 4090)**, the spot, 4K DLAA: the brightness step at screen row 1046/1047 went from -9.6
  (1.4.0: -9.5) to +0.1; the pillar, racks and hologram below the line are lit again. GPU time per 5 s at that spot:
  9.0-11.4 ms per frame with the fix, 9.0-11.2 ms without (no measurable cost). No change in chapters 4, 8 and 9
  and the prologue rooftop at 4K DLAA, nor at 1080p Native / Quality / Performance and 4K Native / Quality (within
  the run-to-run noise of the camera route). 1440p and 1800p "Full resolution" stay as close to the 1080p picture
  as before or a little closer. Ultrawide 3440x1440 and 5120x1440 ran with it on and off.
- **Measured (Linux, RX 9070 XT, RADV)**, the same spot with 4K "Full resolution": the line is gone and the lower
  half is lit as on Windows; no new warnings in the game log; GPU time 11.1-11.2 ms per frame with and without.
- **Shader cache**: only that shader's cache record carries a new bit (as the soft shadows do), so nothing else is
  rebuilt. A fresh cache builds the same 12,099 shaders and 19,057 pipelines with the fix on or off (+1,883 bytes).
- **No compile wait after the update**: without more, a 1.4.0 cache's record of that shader was refused, its
  pipelines were dropped from the preload, and the game compiled it while the level loaded (one wait of 242 ms on
  the RTX 4090, 17 ms on the RX 9070 XT). Now the shader warm-up (`vk_warmup.cpp`, `RefreshLightTileVariants`)
  reads every cached variant of `ddeea567` (`ReadLightTileMeta` accepts both bit positions), rebuilds the ones
  written with the fix in the other position from the game's code under the same variant number, and only then
  runs the seed check and the pipeline preload, so the preload keeps every pipeline. It also runs the other way
  (`GOW3_LIGHT_TILE_FIX=0` over a 1.4.1 cache). **Measured (RTX 4090)**, 1.4.1 on a 1.4.0 cache: "rebuilt 1 of 1
  light classification variants ... in 0.01 s", "Pipeline warm-up: 18910 of 18910 pipelines in 9.06 s", no pipeline
  record removed, and in play 0 waits for a compile and 0 draws skipped (2 runs; the same update without this step:
  2 records removed, 1 wait of 28 ms, 242 ms the day before); the second start the same with nothing rebuilt. The
  loading screen at that spot: worst frame 33.2 ms in both runs (1.4.0 on its own cache: 34.6 ms). A fresh cache
  seeds as 1.4.0 does (12,099 shaders, 18,893 of 18,894 pipelines) and has the same first-play waits as 1.4.0
  there (14 waits, 81 ms in all; 1.4.0: 14 waits, 103 ms). Test: `test_light_tile_preload.py`.
- **Workaround on 1.4.0**: 4K with "Native (1080p scene)" or any upscaler quality mode has no line.

### FSR 4 files in every package

- **What was wrong**: the packages carried FSR 4's licence and its 24 optimized passes, but not the INT8 model
  files; the launcher's **FSR 4 files > Download** fetched them (about 30 MB) into `fsr4_shaders`. A game started
  without that step (a Steam tile, RecompLauncher, `--play`, a fresh Linux or Deck install) had no FSR 4 and fell
  back to FSR 3.1 with only a game.log line (`vk_fsr4.cpp`).
- **Fix**: the Windows zip, the Linux package and the Deck package hold all 189 files of the v07 INT8 set (30,567,137
  bytes; about 8.9 MB compressed) next to the 24 passes. `tools/fsr4_package.sh` copies them for all three package
  scripts after checking each against `tools/fsr4_assets.sha256` (the SHA-256 list the model's own manifests
  agree with: 192 of 192); `tools/fetch_fsr4_assets.sh` checks the same list after a download. `release_check.sh`
  checks the set in the zip and the licence; `THIRD-PARTY-NOTICES.md` lists the model files (MIT, built by
  FireBurn/Q2RTX at `ae8d628`). The launcher row reads **Installed** at once; **Download** still repairs a missing file.
- **In-game message**: when FSR 4 or FSR 4.1.2 cannot start, the game shows for 10 seconds what it uses instead and
  why (files missing, with the launcher step; a card without INT8 support; anything else, see game.log), in
  English or Spanish with the game's language (`upscaler_notice.h`, test `upscaler-notice-test`).

### Launcher

- `OWL_VERSION` 1.4.1. **Advanced > Previous version** knows the published 1.4.0 zip
  (`KillzoneShadowFall-OWL-1.4.0-windows.zip`, 184,761,178 bytes, SHA-256 `deeec5cd...6448116`), as 1.4.0 knew 1.3.0.

### Tests

- Windows: C++ 98 passed, 0 failed, 1 skipped (needs the game folder); Python 1,317 tests OK. Linux (BuserMachine,
  owl-tools/linux/regress.sh) on the light-tile fix: build, C++ tests, Python and the GPU library's tests pass, boot
  to the menu in 7 s; the warm-up step and the FSR 4 files are run there with the packages.

## OWL 1.4.0 (release date: 2026-12-29)

Release entry, written on 2026-12-28 from the 346 commits between v1.3.0 and owl-1.4 `d3c7e07`, and brought up to
the release build `dbaebc5` on 2026-12-29 (the branches merged after `d3c7e07` are listed at the end of this entry).
The dated development entries, with every detail and every switch, stay below under "OWL 1.4 (in progress)".

Where the numbers come from: one Windows PC (GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11), one
Linux PC (Bazzite, Radeon RX 9070 XT with Mesa 26.3, Ryzen 7 5800X3D, a 4K TV) and one Steam Deck LCD. Every
number below names its machine and its run count where the source gives one.

Not tested (nobody has run these on real hardware): any AMD or Intel graphics card under Windows (so AMD
Anti-Lag 2 and FSR 4.1.2 under Windows, the AMD FreeSync question and every Intel compatibility switch are
unproven); a real 8 GB or 16 GB graphics card and a real 16 GB RAM PC (the video memory and low-RAM changes rest
on players' logs, emulated budgets and unit tests); Intel processors with P and E cores for the new pinning;
NVIDIA and Intel cards on Linux; any Linux system other than Bazzite; a Steam Deck OLED; a Steam Deck held in the
hands (the Deck LCD was driven over the network); battery life and frame generation on the Deck; on the Deck also
the game on its own screen or from a Steam tile, the launcher's folder button, Add to Steam with 1.4.0, an update
or undo-update over an older install, and play past the first minute (the 1.4.0 install check ran in a gamescope
with no screen); an EU copy of the game (CUSA00002); a dlcldr.prx build of eboot.bin; a real exFAT drive; how the
per-weapon-model triggers feel on a DualSense; HDR output together with frame generation looked at on an HDR
screen; "Softer shadow edges" compared on screen.

### Shaders: fewer compile stutters

- **Bigger shipped shader list**: 12,099 variants and 19,057 pipelines (18,894 distinct; 1.3.0: 9,433 and 12,156).
  The new ones come from our own capture flights (chapter recordings with DLSS and other settings, and exports
  recorded on Linux; most of them are the motion-vector pipelines DLSS / FSR use at level start), from players'
  lists, from a Botzone sweep of the 10 base maps and from the 1.4.0 acceptance runs. Every list players sent by
  13:15 (US Eastern) on 2026-12-29 is in (14 lists, 4 players): @Admiralbison (issues #21 and #23), @MonoPhantom
  (issue #25), @akashraj1988 (issues #30, #33, #34, #37, #41 and #42) and @alinaji97 (issues #32, #35, #36, #38
  and #40). Thank you. Lists sent after that go into 1.5. Measured (4K on a cache first used at 1080p, one run each
  on one PC with an RTX 4090; two runs of the same list differ by 30-45 ms in the start frame): against a build from
  the 1.3.0 time, chapter 5 (across_the_wall) waits 84 -> 0 and start frame 475 -> 191 ms, chapter 8 (pyrrhus_deep)
  waits 21 -> 0 and start frame 582 -> 143 ms, both with list5 (11,556 / 17,593; the final list was not run in those
  starts). With the final list (list9, ACCEPT-LIST7-1.4.0.md blocks bz6 and bz8): chapter 6 first 4K start 0 waits /
  281 ms (list5: 49 waits, 2,183 ms / 1,309 ms, a run whose preload Windows maintenance slowed); chapter 5 second 4K
  start 5 waits (109 ms) / 420 ms with another program busy (list5 al6: 0 / 170 ms); chapter 8 first 4K start
  17 waits (34 ms) / 262 ms in a start that hit the binary restore (below); chapter 5 1080p on a new cache
  94 and 97 ms (list5: 84 ms). The 1080p seed on a new cache took 24.0 s and its preload 24.0 s with a 3,223 MiB
  peak (list5: 22.6 s, 18.4 s, 3,021 MiB); 4K preload peaks 3,118-3,270 MiB.

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Shipped shader list | 9,433 variants, 12,156 pipelines (1.3.0) | 12,099 variants, 19,057 pipelines (18,894 distinct) | counted in the list |
  | Player shader lists in it, sent since 1.3.0 | none | 14 lists from 4 players | the issues above |
  | Level start, chapter 5, first 4K start: compile waits / start frame / worst frame of the start | 84 / 475 ms / 1,299 ms | 0 / 191 ms / 191 ms | list5, 1 run each |
  | Level start, chapter 8, first 4K start: compile waits / start frame | 21 / 582 ms | 0 / 143 ms (list5); 17 / 262 ms (list9, binary restore) | 1 run each |
  | Level start, chapter 6, first 4K start: compile waits / start frame | 49 / 1,309 ms (list5) | 0 / 281 ms (list9) | 1 run each |
  | Level start, chapter 5, second 4K start: compile waits / start frame | 0 / 170 ms (list5) | 5 / 420 ms (list9) | 1 run each |

- **No more compile stutter on the first camera turn of a level** with DLSS, FSR or frame generation (issue #22).
  About 250 pipelines that write motion vectors were never preloaded; the warm-up now loads them. Windows PC, 4K
  DLSS Performance, limit 60, same camera sweep, preload off -> on, worst frame of the first turn: chapter 2 at
  FOV 100 97.1 -> 25.2 ms (compile waits 115 -> 49), chapter 2 at FOV 150 95.6 -> 48.8 ms (122 -> 55), chapter 4
  at FOV 150 161.7 -> 18.3 ms (148 -> 24), chapter 2 at FOV 150 with DLSS frame generation 194.8 -> 42.5 ms
  (142 -> 59). Peak memory in the warm-up is 0.6-1.0 GiB higher. `GOW3_MOTION_PRELOAD=0` turns it off.

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Worst frame of the first turn (compile waits), chapter 2, FOV 100 | 97.1 ms (115) | 25.2 ms (49) | Windows PC, 4K DLSS Performance, limit 60, same camera sweep, preload off -> on |
  | The same, chapter 2, FOV 150 | 95.6 ms (122) | 48.8 ms (55) | the same |
  | The same, chapter 4, FOV 150 | 161.7 ms (148) | 18.3 ms (24) | the same |
  | The same, chapter 2, FOV 150, DLSS frame generation | 194.8 ms (142) | 42.5 ms (59) | the same |

- **A new shader cache is seeded with the motion-vector shaders too**, so the first level start with an upscaler
  no longer freezes for seconds. Windows PC, prologue, 4K scene with FSR: before, 176 compile waits in the first
  frame and a frame of 5.3 to 5.5 s (3 runs); now 0 compile waits in the start frame and a start frame of 336 and
  349 ms (2 runs). A cache that was seeded without an upscaler gets them in a one-time top-up at the next start:
  19.9 s (1 run) where the first version of the top-up took 69.9 s (1 run). The start right after that top-up
  still waited for 143 pipelines in its start frame (713 ms, 1 run): they have no use history yet.

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | First level start on a new cache: compile waits in the start frame / the start frame | 176 / 5.3-5.5 s | 0 / 336 and 349 ms | Windows PC, prologue, 4K scene with FSR; 3 runs before, 2 after |
  | One-time top-up of a cache seeded without an upscaler | 69.9 s (first version) | 19.9 s | 1 run each |

- **"Share my shader list" keeps the motion-vector pipelines.** Before, each 4K run's export dropped 308-322 of
  them. No change to the list format.
- **Preloaded pipelines are found at their first draw.** They were stored under a key the first draw did not look
  up, so in some development builds nearly all were compiled again in the game (chapter 2: 301 compile waits,
  1355 ms, in a first frame of 1423 ms). Fixed before any release carried it.
- **Tessellation shaders are built by the warm-up** (before: about 22-25 ms each on the GPU thread, two in the
  first frame of chapter 2 and four in chapter 5 on a first visit). `GOW3_WARMUP_TESSELLATION=0` turns it off.
- **Level start, smaller pieces**: the game's memory is mapped in 4 MiB views on Windows (a third of the texture
  pages faulted again in the start frame before), and the copy threads write-protect new textures' pages. Both
  are on by default (`GOW3_VIEW_MB=0`, `GOW3_DEFER_PROTECT=0` turn them off).
  Not measured against 1.3.0 on the final build, so no gain is claimed for this item on its own. One run per number
  on a development branch: chapter 2 187 ms, chapter 5 96 + 97 ms or 214 ms (1.3.0 notes: chapter 2 209-237 ms,
  chapter 5 169-226 ms).
- **A 1.3 cache that was only filled by play gets the shipped list at the first start of 1.4** (the late seed). A
  cache that was never filled from the shipped list is topped up from it once; `GOW3_WARMUP_LATE_SEED=0` turns it
  off. Measured (one run each, RTX 4090, NVMe, chapter 1, with the list before issues #30 to #38, which adds
  about 4 s): about 35 s once on a 1.3.0 cache (6.1 s cache read,
  6.5 s variants, 2.1 s writing, 18.1 s converting the old store; peak 2.9 GB), later starts about 7 s. A start
  killed during the seed recovers on the next start; the one shader being built then is built later, when needed.
  With list5 (one run each, RTX 4090, 4K, LEVELSTART-14.md al6 and al7): a seed on a new cache 18-20 s with a 3.0 GB
  peak (chapter 5 18.4 s, chapter 8 19.6 s); the preload on a later start with the cache kept 9.1 s in chapter 5 and
  9.2 s in chapter 8, peak 3.1 GB. Later starts take about 7-10 s, depending on the chapter. With the final zip
  (dbaebc5, WINDOWS-QA-1.4.0.md, 1 run, 1080p native, extracted over a 1.3.0 folder): the top-up wrote 2,266 shaders
  and 5,536 pipelines in 6.0 s, 43 s of preparation once, preload peak 3,240 MiB (1.3.0's own first start:
  7,983 MiB); the first start with FSR 3.1 frame generation then added 554 motion-vector shaders and 1,704 pipelines
  in 1.7 s; later starts about 9 s.
- **A pipeline binary that every pipeline holds is kept once**: one handle in memory and one file on disk,
  instead of a copy in every pipeline's file. On NVIDIA every pipeline with a packed shader held the same 2 MiB
  binary, so a start on a cache seeded earlier spent 58-65 s in the pipeline preload against 24-27 s in the
  session that seeded it (Windows PC, 4K, blocks b19 to b22; 11180 files, 22.5 GB for the shipped list). An older
  pipeline file is written again without its copy when it is restored. `GOW3_SHARED_BINARIES=0` is the old way.
  Preload on the start after the conversion: about 6.6 s, peak about 2.8 GB (one run, RTX 4090).
  Disk use after the conversion, measured once on a development build: 22.5 GB -> 173 MiB.

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Pipeline preload on a start with a cache seeded earlier | 58-65 s | about 6.6 s (peak about 2.8 GB) | before: Windows PC, 4K, blocks b19 to b22; after: one run, RTX 4090 |

### Memory: RAM and video memory

- **Less stutter on 32 GB PCs with a big shader cache** (a player's RTX 5090 PC kept preloaded pipelines until
  only 2.4 GB of RAM was free). The shader preload now leaves a quarter of the RAM free (2.5 to 8 GB) and keeps
  the pipelines you use most first; with an AI texture pack selected it leaves more. The texture pack copies at
  most 64 MB per frame (was 256), reads 128 MB ahead, and takes no new textures while under 2.5 GB of RAM is
  free. game.log says "OWL note: RAM is tight" when the rule cut the preload. Windows PC, 4K, pack Best, at the
  title screen after the preload: 7.3-8.5 GB of RAM free. The player's stutter itself was not reproduced here.
- **Not fixed: a rare start that runs short of RAM.** When the driver's own pipeline cache has lost part of the
  pipelines, a window of 64 pipelines the preload makes from their shaders goes over the 15 ms rule
  (`FromShadersSlowNs`) and the rest is restored from OWL's stored binaries (2 MiB each): preload peak about 11.7 GB
  instead of about 3.1 GB, "RAM is tight", part of the list left to the game, more start waits. Seen in 4 of 172
  logged test starts with a preload (b28 with an older list, al5 with list5, bz5 with list8, bz6 with list9;
  ACCEPT-LIST7-1.4.0.md); pre-existing, and these runs do not show that the bigger list makes it more likely. The
  game did not crash in bz5 or bz6. Guard in 1.4.0 (B only): the pipeline preload now switches to restoring from the
  binaries only after two slow windows of 64 in a row, not one (`FromShadersSlowWindows` = 2): on the test PC a
  single slow window had made it restore thousands of pipelines at about 2 MiB each, for no gain in speed.
  Unit-tested only (test_pipeline_binary_cache): it never had a game run, because a driver cache that has lost
  pipelines could not be forced. It does not fix this start. For 1.5: a memory cap for the restored pipelines
  (4096 MiB), and why the NVIDIA driver cache loses pipelines.
- **The low-memory note names the page file** when the page file, not the RAM, is the limit (issue #5: 16 GB of
  RAM, a 2.9 GB page file, 9.3 GB of free commit).
- **Video memory on 8 GB cards** (issue #18: native 4K crashed a player's RX 9060 XT 8 GB in a level load while
  1440p ran). When an allocation is refused the game now gives idle memory back and tries again before it
  closes; cards under 12 GB reserve less for upload buffers and use smaller memory blocks (emulated 8 GB runs
  before: 3.7-3.9 GB held for 2.2 GB in use); FSR 4's own memory is counted (+199 MiB at 2560x1440, Windows
  PC). The launcher greys out scenes that do not fit the card (above 1440p: greyed under 9000 MB, marked tight
  under 12000 MB) and, after a start where the upscaler failed at a big scene, uses the smaller scene next time
  ("Smaller scene" in Check my setup, with a "Try WxH again" button). A quick restart waits up to 15 s for the
  previous game process to leave. Not run on a real 8 GB card.
- **16 GB RAM PCs**: the loading screens no longer spend 2 GiB of scarce RAM on upload buffers (the fill stops
  3.5 GiB short of the free RAM). Unit test only: it cannot be shown on the 32 GB PC.
- **Check my setup warns** about a big texture pack on 16 GB of RAM.
- **The launcher warns when Best is chosen with under 24 GB of RAM** (merged at 0dd0675): a bold red "Warning:" next
  to the choice and one more question, "Use Best anyway"; with the confirm, Best builds and plays as before. The
  rule is on what the system reports: under about 22 GB reported, which means PCs with 16 GB or less. Check my setup
  shows the same warning with the same numbers, and game.log and the bug report get one line saying the player
  confirmed it. On Linux the Check my setup row, the game.log line and the bug-report line were checked on the Steam
  Deck (1 run each, launcher code of e111d54): it reads 15360 MB, "This PC has 15 GB". Not tested: a person clicking
  "Use Best anyway" on the Deck (a script wrote the confirm there; the click was tried on Windows with an earlier
  build), a 16 GB PC other than the Deck, a real Best pack on the Deck, playing long with Best (only the log lines
  are proven). RAM read on Windows from the system, on Linux from the online memory blocks.

### Processor: the game makes room when the PC is busy

- **Pinning that lets go.** The game keeps its three main threads on their own cores, as before, but now gives
  the cores up while other programs need them and takes them back afterwards. Windows PC, chapter 2, FOV 150,
  1080p, limit 60, one run each: 4 busy programs on two of the three cores 23.7-30.5 -> 59.0-60.0 FPS (56.5 for
  the first 5 seconds); 16 busy programs on every core 27.5-29.6 FPS with frames up to 130 ms -> 50.7-52.1 FPS
  with frames up to 29 ms; nothing else running 60 -> 60 FPS, cores kept. `GOW3_PIN=hold` is the 1.3
  behaviour, `GOW3_PIN=0` no pinning. Not tested: Intel P/E-core processors, 6 cores or fewer, real background
  work (the load was a test program).

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Nothing else running | 60 FPS | 60 FPS, cores kept | Windows PC, chapter 2, FOV 150, 1080p, limit 60, one run each |
  | 4 busy programs on two of the three cores | 23.7-30.5 FPS | 59.0-60.0 FPS (56.5 for the first 5 s) | the same |
  | 16 busy programs on every core | 27.5-29.6 FPS, frames up to 130 ms | 50.7-52.1 FPS, frames up to 29 ms | the same |

### Frame pacing, frame limits and variable refresh

- **More frame limit choices**: 30, 45, 60, 75, 90, 120, 144, 240, unlimited, and three that follow the monitor:
  Monitor refresh, Half refresh, Just under refresh (138 at 144 Hz, 59 at 60 Hz).
- **Heavy scenes at a wide field of view** (issue #22, 4K DLSS Performance, limit 60, Windows PC). The game
  no longer waits for the graphics card after each stream-out draw: waits of 48-59 ms per second became 3-13 ms
  at FOV 150 in chapter 2, windows with a 99th-percentile frame over 20 ms went from 10 of 21 to 2 of 20, and the
  worst frame in chapter 5 from 98 to 31 ms. It also submits its work every 256 draws: chapter 2, FOV 150,
  1080p, frames over 25 ms 37 -> 4 in 55 s, 58.2 -> 59.7 FPS (`GOW3_SUBMIT_DRAWS`).

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Time lost waiting for the graphics card, chapter 2, FOV 150 | 48-59 ms per second | 3-13 ms | Windows PC, 4K DLSS Performance, limit 60 |
  | Windows with a 99th-percentile frame over 20 ms | 10 of 21 | 2 of 20 | the same |
  | Worst frame, chapter 5 | 98 ms | 31 ms | the same |
  | Frames over 25 ms in 55 s / frame rate (submit every 256 draws) | 37 / 58.2 FPS | 4 / 59.7 FPS | chapter 2, FOV 150, 1080p |

- **Pacing summary and pacing advice.** game.log gets a "Pacing summary" line every 30 s; when the game runs
  under its limit the launcher shows one line of advice under the FPS limit (the next refresh divisor on a
  fixed-refresh screen, a steady limit on a G-Sync / FreeSync / VRR screen with frame generation). The saved
  limit is never changed. New Display setting "My screen has variable refresh (G-Sync, FreeSync or VRR)": Auto,
  Yes, No. On NVIDIA the driver is asked; AMD and Intel are not asked (an AMD helper exists, off by default,
  unproven on a Radeon).
- **Movies and screens without a 3D scene are capped at 60 FPS** when the limit is above 60 or off (before, on
  the Linux PC: a prerendered movie ran at 2,000-2,800 FPS at about 300 W, and the chapter 2 opening movie took
  the graphics card from 46 to 93 C in about 90 s). On by default (`cap_movie_fps`).
- **`GPU busy:` lines in game.log** and `GOW3_COMPILE_WAIT_LOG=1` for diagnosing a slow frame.

### Frame generation

- **HDR output no longer switches off with frame generation**: implemented, not yet looked at on an HDR screen (`GOW3_FG_HDR=0` gives the 1.3 behaviour; about 33 MB of
  video memory per generated frame at 4K). A bug that made generated frames about 20 percent brighter was fixed
  on the way.
- **Frame generation really doubles the frames in scenes like the chapter 1 bedroom** (issues #11 and #31). A
  depth-only draw started a new frame there, so most generated frames were lost and the picture fell back to
  unscaled frames. Linux PC, FSR 3.1 quality at 1080p with FSR 3.1 frame generation 2x, limit 60: 1.25-1.32 ->
  2.00 frames shown per game frame; the Windows build under Proton 1.45-1.49 -> 2.00. Windows PC, 60 lock at
  1440p: 2.00 shown per game frame, spacing spread 0.34 ms.

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Frames shown per game frame, native Linux build | 1.25-1.32 | 2.00 | Linux PC, FSR 3.1 quality at 1080p, FSR 3.1 frame generation 2x, limit 60 |
  | The same, Windows build under Proton | 1.45-1.49 | 2.00 | the same |

- **"Base frame rate"** next to frame generation (Follow the frame rate limit, 30, 35, 40, 45, 50, 60, Unlimited,
  Match my monitor): the rate the game itself runs at. A sentence under it says what you get, for example "The
  game runs at 40 FPS, you see 80 (frame generation 2x)".
- **With frame generation on and VSync off, the automatic present mode is Fifo** instead of Immediate. Windows
  PC, native 4K, DLSS frame generation, limit 120, chapter 2: 54 game FPS, 1.93 frames shown per game frame and
  10 stalls in 3 minutes with Fifo, against 30 game FPS and 100 stalls with Immediate. A present mode you chose
  yourself is kept (`GOW3_FG_PRESENT=immediate` gives the old choice).

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Game FPS / stalls in 3 minutes | 30 / 100 (Immediate) | 54 / 10 (Fifo; 1.93 frames shown per game frame) | Windows PC, native 4K, DLSS frame generation, limit 120, chapter 2 |

- **Plainer advice**: the launcher warns when your options make the game run under 40 FPS with frame generation,
  or on a 60 Hz screen (2x there is a 30 FPS game). Frame generation stays off by default.

### Steam Deck and Linux

- **Native Linux build** (no Wine, no Proton), as a folder package with `install.sh` (to
  `~/Games/KillzoneShadowFall-OWL`, no root), `undo-update.sh` (one step back is kept) and `uninstall.sh`. There
  is no automatic update on Linux. Tested on one PC only (the Linux PC above). The launcher opens as a page in
  the browser there, says "Native Linux port" under the title (not "Native Windows port") and shows Linux
  folder paths with "/"; DLSS, XeSS and FSR 4.1.2 are greyed out with the reason; cheats, free camera, photo mode
  and third person work as on Windows; menus and movies are capped at 60 FPS; the shipped shader list's keys
  match (before: chapter 5 recompiled 403 fragment shaders on a first visit, about 3 s of frozen frames); AI texture
  packs can be built on Linux (RX 9070 XT build times: 7 min / 4 h / 4.5 h for the three presets) and are
  very close to the Windows ones (36 textures: 45 to 51 dB on average, lowest 37.7 dB; not compared side by
  side). Built on the work of Lesca, locossaurorex, TheRhysWyrill, HilistonGit, darokk
  and deadcoalminer (all GPL-2.0).
- **Steam Deck**: Auto, "Use the automatic preset" and the 60-second test give the Deck profile: 720p with FSR 1 to
  1280x800, 30 FPS limit, VSync, frame pacer, 4096 MB video memory budget (`KZSF_DECK_PROFILE=1/0`). Deck LCD,
  measured 2026-12-27 and 12-28: with the limit off the chapter 5 crowd scene runs about 32 FPS (31.8 to 32.7 in
  5 runs) at the chip's 15 W limit; at the 30 limit that scene held 30 (3 runs) and so did a 15-minute stretch
  (1 run, chip at 85 C, fan about 5,900 rpm); the first scene of chapter 1 dipped to 22 to 28 FPS for about
  35 seconds (2 runs). The PC-style 1080p picture ran 22 FPS in the heaviest view (2 runs). A 40 Hz panel setting
  never reached 40 in heavy scenes (24 to 32, 2 runs). Detection is by board name ("Jupiter" read on a Deck LCD;
  "Galileo" for the OLED is from the Linux kernel's list, not seen here). Installed and started from a
  release-candidate Linux package (2026-12-29, 1 run, 13 of 13 checks, driven over the network in a gamescope with
  no screen): a fresh install (273 MB), the profile applied by itself; the very first start seeded 11,029 shaders
  and 16,199 of 17,593 pipelines (list5) in 19.7 s and warmed up 16,038 pipelines in 49.8 s, menu after about
  3 minutes; the second start's warm-up 2.6 s; chapter 1 85 s after Start (Normal), first scene mean 29.7 FPS
  (lowest 25.8), 1 compile wait of 54 ms, APU peak 74 C; uninstall.sh --keep removed the program and kept user/.
  An update over an earlier 1.4 install on the Deck (stand-in home, 2026-12-29, 1 run each): install.sh as an
  update, undo-update.sh back and the update again, 12 of 12 checks with user/ unchanged, with the 7ce481a package
  and again with the dbaebc5 package (the release); the updated copy reached the menu in 6-8 s. With the 720p
  patch that ships, the chapter 1 opening held a locked 30 FPS (3 runs: 2 as the control arm of the Deck-only
  patch test below, 1 with the dbaebc5 package).
- **Add to Steam** on Windows and Linux, named "Killzone Shadow Fall" so cover-art tools find it, with seven
  Steam Input templates (Deck, Steam Controller, Xbox, DualSense, DualShock 4, Switch Pro, generic) and a new
  button-prompt style "Steam (Deck / Steam Controller)" drawn in OWL's own glyphs.
- Not proven: see the list at the top; details in `packaging/linux/kzsf-folder/README-Linux.md` and
  `packaging/deck/README-Deck.md`.

### Intel graphics (test builds, nothing confirmed)

- **Intel compatibility mode** (Automatic on Intel cards, Always, Never; `GOW3_INTEL_COMPAT`) for the black
  picture on a Core Ultra integrated GPU (issue #14) and the white dots on an Arc A750 (issue #29). Three rounds
  of test builds were made for the reporters; round 3 carries two candidate fixes because no Intel card was at
  hand to tell which part differs. Nothing is confirmed fixed on Intel hardware.

### AMD cards (not tested under Windows)

- **AMD Anti-Lag 2** (off by default) and **FSR 4.1.2 through AMD's FidelityFX SDK 2.4.0** (experimental, off, a
  download button of about 36 MB). Neither has run on a Radeon under Windows. On the Linux PC (RX 9070 XT),
  Anti-Lag 2 ran with the Linux build (2 runs: the log shows the driver holding the game before it reads input,
  16.32 ms per frame at a 60 limit; the input delay it saves was not measured) and FSR 4.1.2 with the Windows
  build under Proton.

### Launcher

- **New layout**: five pages (Play, Graphics, Controls, Help & setup, Advanced) plus Extras; Quick settings on
  the Play page; Graphics in three tabs (Picture, Display & sound, Performance). Every setting is unchanged; the
  classic view is untouched. English and Spanish.
- **First setup and the 60-second test**: a short wizard (game folder, health check, test or skip, settings for
  this PC). The test starts Offline Botzone by itself and proposes scene size, upscaler, frame generation and
  limit; nothing is written before you press "Use these settings", and there is an undo.
- **An update keeps the previous version**: Advanced > Previous version goes back, with the settings from before
  the update or today's. From 1.4, going back to 1.3.0 can fetch the 1.3.0 zip from GitHub after a click,
  checked against its SHA-256.
- **The updater checks the SHA-256** of the downloaded zip against the release; a file that does not match is
  deleted unopened and nothing is changed.
- **Self-service diagnostics**: Check my setup records plain facts about the game files (never the files),
  "Copy summary", "Create support file"; drive type warning for a spinning disk; "Your last session" panel;
  "Graphics card for the game" on PCs with two cards; AI texture pack presets show the measured build time on
  measured cards (RTX 4090: 5 min / 3.5 h / 4 h).
- **Third-party notices**: `licenses\THIRD-PARTY-NOTICES.md` and the licence text of every shipped library.
- Still gated: the Benchmark page's Run button (`KZSF_BENCH=1`) until a real run on a test copy has passed.

### Controllers

- **DualSense adaptive triggers per weapon** now read the weapon's name (in 1.3 the log said weapon '?' and
  SMGs felt like the rifle), and a new style "per weapon model" (`adaptive_trigger_style=model`,
  `user\dualsense-triggers.ini`, off by default, not tuned on a pad). An info box says the DualSense features
  need Steam Input off.
- **Pads without a touchpad**: hold L3 and press the D-pad for the four touchpad swipes (OWL commands). On by
  default; Off, L1 or R1 in the launcher. Tested with a virtual pad only, not yet with a real Xbox pad.
- **Generic and DirectInput pads**: "Set up a controller" in the launcher (`user\pad-mappings.txt`).
- **Crash replay**: the last 5 sessions' pad input is recorded locally so a crash can be played back
  (`GOW3_PAD_REPLAY`, on by default, nothing leaves the PC; docs/crash-replay.md).

### Picture

- **Picture adjustments**: brightness, contrast, saturation, gamma (live), sharpening by RCAS or CAS, a
  colour-blind filter (protanopia, deuteranopia, tritanopia, with strength) and "HUD screen area" 90 to 100 %.
  At the neutral defaults the picture is unchanged (all 16.7 million 8-bit colours rendered, 0 pixels differ).
- **Shadow quality** (experimental): standard, high, ultra, max; +14 / +54 / +110 MiB of video memory. And
  **Softer shadow edges** (experimental, off, `soft_shadows=1`, issue #26), not compared on screen yet.
- **AI texture packs cover the textures the game's update changed** (483 update patches read; a chapter 2 dump
  of 871 textures went from 867 to 871 matched).

  | What | Before | After | How it was measured |
  |---|---|---|---|
  | Textures of a chapter 2 dump matched by the pack | 867 of 871 | 871 of 871 | 483 update patches read |

### Fixes by issue

- **#24** (and RecompLauncher "Won't launch"): the game + update folder view no longer needs symbolic links to
  work: hard links, long paths, exFAT and network shares are handled, with a plain message when Windows refuses.
  Not tested on a real exFAT drive or on the reporter's PC.
- **#28** (EU copy CUSA00002, "error code 3"): the launcher can set the language files aside. Built from logs
  only: no EU copy was at hand.
- **#5, #19** (copies whose eboot.bin needs dlcldr.prx): the game now answers the call these copies stop on, and
  the launcher explains the stop in plain words. Unit tests only: no such copy was at hand.
- **#22**: see "Heavy scenes at a wide field of view" and the first-camera-turn fix above.
- **#18**: see "Video memory on 8 GB cards" above.
- **#11, #31**: see "Frame generation really doubles" above.
- **#14, #29**: see "Intel graphics" above. Open.
- **A rare stop with exit code 23** in draw preparation is recovered instead of closing the game (seen in 1 of
  12 runs of chapter 2 at FOV 150 on 2026-12-27).
- From shadPS4 0.22: an event-queue thread race fix and three texture-cache fixes.

### Tried and removed, or left off

- Deck-only text fix at 720p: left out. At 720p on a 16:10 screen (the Steam Deck's 1280x800) the menu footer and
  the loading tip can sit high or be cut off (the Select button shifted left); not seen on 16:9 screens. The
  Deck-only fix cost about 8 FPS at the 30 FPS preset (chapter 1 opening on a Deck LCD: 21.6 FPS against a locked 30
  without it), so it was reverted and 1.4.0 ships with the known issue. For 1.5: text that fits 720p on 16:10 (Deck)
  without costing frame rate.
- Adaptive base frame rate with frame generation: removed, it lost frames (Windows PC, 4K, chapter 2: 50.9 game
  FPS against 57.3-58.7 with a plain 120 lock).
- Paced texture uploads at level start (`GOW3_UPLOAD_PACE_MB`): in the build, off by default.
- AMD FreeSync state helper: off by default, unproven on a Radeon.
- `GOW3_CE_DUMP=targeted` (command thread): proven in 60 runs, off by default in 1.4, a candidate for 1.5.

### Merged after d3c7e07 (in the release build dbaebc5)

- **RAM5** (`claude/14-ram5c`, from `claude/14-ram5b`): the texture pack takes only the commit the game leaves free;
  a refused allocation gets a 384 MiB reserve back while the pack and the texture cache give back idle memory, a
  refused buffer does the same, and if that is not enough the game ends with an out-of-memory line (exit 21) and the
  launcher's hint that names the render resolution and the texture pack; the tiny warm-up keeps the pipelines the
  game used before. Simulated with a commit cap the setting does not fit (4K + Best at 12,492 MiB, 1440p + Balanced
  at 9,318 MiB; RAM5-14.md 3.15): before, 4 of 4 starts crashed (`std::bad_alloc`); with `802c2c5`, 4 of 4 ended
  with the out-of-memory line; with the earlier `81ffbe4`/`1d59e6c`, 1 of 8 crashed inside the NVIDIA driver.
- **Video memory budget** (`claude/14-vram-budget-on-144`, issue #18): the game asks the driver's budget
  (VK_EXT_memory_budget) before an image, a device buffer or an arena slab; buffers and slabs past it go to system
  memory, and an image past it first makes the game give back idle staging and images (VRAM-BUDGET-14.md).
  `GOW3_VRAM_BUDGET_CHECK=0` turns it off. The final Windows QA's log: budget check on, 0 images over the budget
  (RTX 4090). Not tested on a real 8 GB card.
- **Pacing:** no default changed for 1.4. The frame limit and the frame pacer keep their 1.3 defaults; the *My screen has
  variable refresh* setting and the pacing advice line are advice only; the adaptive base limit was removed (above).

## OWL 1.4 (in progress)

- Launcher: **self-service diagnostics** (fewer issues, better issues). "Check my setup" now records plain facts about the
  game files (eboot.bin size and SHA-256 and which build it is, dlcldr.prx size/hash/export names, sce_discmap_patch.plt,
  symbolic links allowed or not) - never the files - and puts them in game.log and the support file (`game-files.txt`).
  Every warning says when to open an issue instead; new warning for a big texture pack on 16 GB of RAM; after a failed
  start the message names the likely cause and the fix first (exit code only as a footnote) with **Copy summary** and
  **Create support file** buttons. **Copy summary** puts a short plain-text summary (OWL version, Windows, graphics card,
  memory, game build facts, findings, last error line) on the clipboard to paste in an issue. EN + ES.
- Launcher: **a game + update folder that cannot be read says which file and what to do** (GitHub issue #24: RecompLauncher,
  a separate update folder, "error code 1", `prepare failed: [Errno 22] Invalid argument: ...\gu-xxxx\sce_module\libc.prx`).
  The combined view is now checked by reading its key files whole (as the preparation does) and by the plain path the
  preparation uses; when that fails, or a link cannot even be made, the small folders are copied instead of linked;
  a folder past MAX_PATH is no longer linked as a file. Windows can also refuse every junction and symlink a
  standard user made (Windows "redirection trust": a read through them fails with the same Errno 22); the view is now
  probed by a second process, started the way the preparation is, and is made again with real folders and hard
  links only (1.8 s for 6500 files; next to the game when the game is on another drive). If it still fails, the crash window names the file, the
  Windows reason, the three folders and four things to try (merge the update into the game folder, one NTFS drive with
  short folders, OneDrive "Always keep on this device", antivirus). Any other "prepare failed" with an unreadable
  file gets a plain hint with that file. The cause on the reporter's PC is not proven.
- Game + update view: **long paths and exFAT** (issue #24): links are made through the `\\\\?\\` form, so folders past 260
  characters are linked as folders (and junctions, made with the file-system call, read back) even with Windows' long paths
  off; an OWL folder on exFAT/FAT32 (no links) builds the view in the temporary folder, with a warning in Check my setup;
  the game names a missing or unreadable file with its path, and says when the copy is not the US 01.81 one (EU disc).
- Launcher: **game or update on a network share** (RecompLauncher, `\\\\UNRAID\\roms\\...`, "Won't launch", `Errno 22` on
  `sce_module\libc.prx`): Windows makes a junction to a share without an error and then fails every read through it.
  OWL no longer makes one; it uses a symbolic link when it can (Developer Mode), else copies the small folders and builds the
  combined folder on the share itself, else says plainly: Developer Mode, a local drive, or one merged folder. Check my
  setup warns about it.
- Launcher: **a small Windows page file is named** in the low-memory note and in Check my setup when it makes the
  shader warm-up run lighter or not at all (GitHub issue #5: 16 GB RAM, 2.9 GB page file, 9.3 GB of free commit).

- Game: **less stutter on 32 GB PCs with a big shader cache** (a player's RTX 5090 PC kept shaders until only 2.4 GB of RAM was free). The startup shader preload now leaves a quarter of the RAM free for the game (2.5 to 8 GB), and keeps the shaders you use most first: the game notes which pipelines it draws with (`owl-pipeline-use.txt` in the shader cache) and the next start preloads those first. The texture pack copies at most 64 MB per frame (was 256 MB), reads at most 128 MB ahead, and loads no new textures while less than 2.5 GB of RAM is free. When memory is tight the log says so in plain words ("OWL note: RAM is tight ..."), with what helps, and the launcher shows it near Play after that run.

- Launcher: **a language the game cannot use is set aside** (GitHub issue #28: a European copy, CUSA00002,
  Windows in Spanish; the campaign stopped with "error code 3" on `cache:lumps/spanish/...speech.core`).
  When a run ends with the game's own "could not load the data file cache:lumps/<language>/..." message,
  the next start uses another complete language of the copy (Automatic and a chosen one alike; `game.log` says
  so), and the crash window names the language instead of the general "game file missing" advice. Choosing
  another language or game folder tries it again. Whether English works on a European copy is not known: this
  helps only if the copy has another complete language. Tested with logs only, not with an EU copy.

- Game and launcher: **crash replay** (optional recording of your controller input). The game writes the buttons and sticks of each session (numbers only) next to its log, the last 5 are kept, and *Create support file* has a button to add the newest one (never in by itself); a helper can replay it with `GOW3_PAD_REPLAY`. On by default, local only, off in Controller > *Record my buttons and sticks*. `docs/crash-replay.md`, tests `tests/test_pad_record.c`, `tests/test_crash_replay.py`.

- Launcher: **Add to Steam** and **Steam Input templates** (Settings). *Add to Steam* puts the game in your Steam library as a non-Steam shortcut with pictures made from your own game folder; *Install* copies seven Steam Input layouts (Deck, Steam Controller, Xbox, DualSense, DualShock 4, Switch Pro and generic pads; eight template files, the Xbox layout comes for two pad types), among them one for the Steam Deck that puts the OWL drone's four commands on the rear buttons (idea: Hiliston's Steam Deck edition, GPL-2.0). Not yet tried inside Steam. `docs/steam-input/`, `launcher/kzsf_steam.py`, `tests/test_steam.py`.

- **Steam Deck: Auto gives the Deck profile, and Check my setup says what is known.** On a Steam Deck the *Auto* graphics preset, *Use the automatic preset* in Check my setup and the 60-second test now set the Deck profile (720p with FSR 1, a 30 FPS limit, frame generation off) instead of the game's 1080p at 60, which ran about 22 FPS in heavy scenes there. Check my setup no longer tells Deck owners that FSR 3.1 can make the game lose the graphics card: that crash is reported on Windows PCs with Radeon RX 6000 cards, and on a Deck FSR 3.1 stays off as a precaution and because it ran slower. Its button on a Deck goes back to the Deck profile's picture; measured on one Deck LCD, covered by tests, not pressed by hand on a Deck. Only a Steam Deck itself (LCD or OLED, told by its board name) is set up this way: another Valve machine is treated like any PC, and `KZSF_DECK_PROFILE=1` or `=0` switches the Deck set-up on or off by hand.

- Game and launcher: **controllers SDL has no mapping for** (generic, DirectInput, adapters). The game names them in `game.log`; Controller > *Set up a controller* asks for each button in plain words and saves the map to `user\pad-mappings.txt`, read at the next start. Tested with a virtual pad only, no real generic pad yet. `docs/controller-setup.md`, `launcher/kzsf_genpad.py`, `tests/test_genpad.py`, `tests/test_pad_learn.c`.

- Game: **fewer frame drops when turning at a wide field of view** (GitHub issue #22: FOV 150, chapter 2 woods).
  The stream-out captures the game reads back (Killzone's GS keeps the triangles near a point; decals use them)
  made the GPU thread stop and wait for the GPU about once a frame: each capture after the first in a command
  buffer flushed it and waited for the GPU to finish, 3-12 ms each, more of them the more is in view. Now it only
  submits the command buffer (the game still gets each capture as soon as the GPU has made it); a wait is left only
  where a lap of the ring would overwrite copies not yet written back. 4090 + 5800X3D, the reporter's settings
  (4K, DLSS Performance, limit 60): stream-out waits 48-59 -> 3-13 ms per second at FOV 150 in 2:2, 93 -> 44 at
  5:0; 5-second windows with p99 over 20 ms after the first turn 10 of 21 -> 2 of 20; worst frame at 5:0 98 -> 31 ms.
  The first camera turn after a load still has one 30-45 ms frame. `gpu/shim/gow3_streamout_ring.h`, unit test
  `tests/test_streamout_ring.cpp`; details `owl-tools/research/FOV150-ISSUE22.md`.

- Game: **the stream-out fence no longer waits for most of a frame** (issue #22, follow-up). The command buffer the
  frame's draws go into was submitted only at the fence after a capture, so the GPU started that work late and the
  fence waited for all of it. It is now also submitted every 256 draws (`GOW3_SUBMIT_DRAWS`, 0: as before). 2:2 at
  FOV 150, native 1080p on this test PC: 6.4 -> 0.4 ms per fence wait, frames over 25 ms 37 -> 4 in 55 s of turning,
  58.2 -> 59.7 FPS. Frame generation 2x unchanged (30 game FPS shown at 60, p99 33.4 ms).
- Diagnostics: the *GPU busy* line adds each frame's GPU time (99th percentile and worst frame); with
  `GOW3_FRAME_STATS=1` each Stall line names the busiest threads of that frame and `GOW3_STALL_MS` sets the threshold.

- DualSense: **adaptive triggers per weapon model** (optional; triggers stay off by default). *Trigger feel* has a
  third choice, *Per weapon model* (`adaptive_trigger_style=model`): owl-1.4's class feel, refined per gun from a
  table (the M6 revolver's long pull, the minigun's heavy wall and buzz, the LSR44's charged shot, the VC30's hard
  break, the StA-14's crisp click...), and `user\dualsense-triggers.ini` can change any row while you play (read
  again on save; bad lines skipped and logged by number). Guns without their own row feel exactly as with *Per
  weapon* (tested byte for byte). The built-in rows are first guesses; the feel is not yet tuned on a pad.
  `src/pad_trigger_table.h`, unit test `tests/test_pad_trigger_table.c`, details in `docs/dualsense_triggers.md`.

- Game: **shipped shader list +257 variants and +457 pipelines** (now 10,076 variants and 13,168 pipelines) from the developer's Botzone runs: Offline Botzone on each of the 10 base multiplayer maps, 4 minutes each, started with no input by the test-only `GOW3_BOTZONE_AUTO` switch (`tools/botzone_sweep.ps1`). 315 of the new pipelines use a shader that only multiplayer maps have; the other 142 use shaders the campaign shares (weapons, characters). Same list format, recipes only; `ship-locations.tsv` grew by the rows they need.

- Game: **Softer shadow edges** (experimental, off by default; Graphics tab, in-game OWL page, `soft_shadows=1`, or 
  `GOW3_SOFT_SHADOWS=1`). The sun shadow resolve filters the cascade nearest you with a 5x5 PCF; this makes it 7x7 
  (sixteen depth-compare gathers instead of nine, same bilinear weights, 1/49), so edges soften instead of only 
  getting narrower when Shadow quality is raised. Only the two resolve shaders change (`566b9758`, `14caf2b6`); 
  they are cached under their own name, nothing else in the shader cache is invalidated, and the setting applies 
  when the game starts. Not yet compared on screen. Details: `owl-tools/research/SHADOW-FILTER-14.md`.

- Game: **Softer shadow edges** now covers the far cascades too (same switch, still off by default): cascades 1 and 4
  go from 3x3 to 5x5 samples and cascades 2 and 3 from one bilinear compare to 3x3 (the blocky, stair-stepped sun
  shadows on walls at a distance, issue #26, are these cascades). Cost not measured on a slow card.
- Game: **shipped shader list +386 variants and +555 pipelines** (now 9,819 variants and 12,711 pipelines) from the list @Admiralbison sent on GitHub (issue #21, OWL 1.3.0). Almost all of the new recipes belong to multiplayer / Botzone maps. Same list format, recipes only; the shipped `ship-locations.tsv` grew by the rows they need.
- Game: **shipped shader list +279 variants and +771 pipelines more** (now 10,355 variants and 13,939 pipelines), from the lists @Admiralbison (issue #23) and @MonoPhantom (issue #25) sent on GitHub (OWL 1.3.0). Issue #21 (@Admiralbison) was already in the list. Both new lists hold campaign and multiplayer / Botzone recipes. Recipes only; the shipped `ship-locations.tsv` grew by the rows they need.
- Game: **shipped shader list +967 variants and +1,117 pipelines** (now 11,322 variants and 15,056 pipelines), mostly the motion-vector pipelines DLSS / FSR use at the start of a level. Recorded in the developer's test runs of chapters 1-5 and 7-10 (4K FSR 3.1 Native AA and DLSS, FOV 100 and detail 100 on two chapters) on Windows, plus 7 recordings made on Linux. Checked offline against the game files: 10,792 identical, 3 identical with another descriptor guess, 0 mismatched, 0 faulted (527 motion-vector shaders cannot be compared offline). Measured on the RTX 4090 test PC, 4K, new shader cache, one run each: motion-pipeline waits at the start of chapter 5 84 -> 0 and chapter 8 21 -> 0, the first frame 475 -> 146 ms and 582 -> 146 ms. Not measured: chapter 6 (its level was not reached in the test runs), other GPUs. Recipes only; `ship-locations.tsv` grew by the rows they need.
- Game: **shipped shader list +234 variants and +2,537 pipelines more** (now 11,556 variants and 17,593 pipelines) from the shader lists players sent on GitHub for OWL 1.3.0: @akashraj1988 (#30, #33, #34, #37) and @alinaji97 (#32, #35, #36, #38). New on top of the list above, each list alone (pipelines / variants): #30 +27 / +0, #32 +21 / +4, #33 +577 / +22, #34 +975 / +50, #35 +100 / +76, #36 +20 / +13, #37 +886 / +106, #38 +129 / +94; the lists overlap, so all eight together add +2,537 / +234. Checked offline against the game files: 11,026 identical, 3 identical with another descriptor guess, 0 mismatched, 0 faulted (527 motion-vector shaders cannot be compared offline). Recipes only; `ship-locations.tsv` grew by the rows they need (5 more game files).
- Game: **shipped shader list +61 variants and +262 pipelines more** (now 11,617 variants and 17,855 pipelines), recorded in the developer's chapter runs of 2026-12-29 (new shader cache, 4K with upscaling, one run per chapter): Windows (RTX 4090) chapters 3, 5 and 8, Linux (RX 9070 XT, RADV) chapters 3, 5, 6, 7 and 8. New on top of the list above, each recording alone (pipelines / variants): Windows chapter 3 +45 / +0, chapter 5 +98 / +0, chapter 8 +51 / +0; Linux chapter 3 +1 / +0, chapter 5 +0 / +0, chapter 6 +64 / +60, chapter 7 +3 / +1, chapter 8 +2 / +0; the recordings overlap, so all eight together add +262 / +61. Chapters 6 and 7 were recorded on Linux only: their 61 new variants were checked offline on Windows, not played there. Checked offline against the game files: 11,064 identical, 3 identical with another descriptor guess, 0 mismatched, 0 faulted (550 motion-vector shaders cannot be compared offline). Recipes only; `ship-locations.tsv` unchanged.
- Game: **shipped shader list +4 variants and +9 pipelines more** (now 11,621 variants and 17,864 pipelines) from the shader list @alinaji97 sent on GitHub (#40, OWL 1.3.0). The list holds 2,056 pipelines; 2,047 of them are pipelines the shipped list already has (the same pipeline key: they differ only in bytes the game does not use, the unused part of the vertex-input and divisor arrays and padding), so 9 lines are new; 2 of them turned out to be listed pipelines as well once their variant numbers are converted to the shipped list's, so 7 pipelines are new. Checked offline against the game files: 11,068 identical, 3 identical with another descriptor guess, 0 mismatched, 0 faulted (550 motion-vector shaders cannot be compared offline). Recipes only; `ship-locations.tsv` grew by the 4 rows the new variants need.
- Game: **shipped shader list +10 variants and +22 pipelines more** (now 11,631 variants and 17,886 pipelines) from the developer's 1.4.0 acceptance runs on Windows (RTX 4090, chapters 5, 6 and 8 at 1080p and at 4K with FSR). With the list before them, the 4K start of chapter 6 still waited for 12 motion-vector pipelines (305 ms); the 13 pipelines that run compiled because the list lacked them are among these 22. Checked offline against the game files: 11,074 identical, 3 identical with another descriptor guess, 0 mismatched, 0 faulted (554 motion-vector shaders cannot be compared offline). Recipes only; `ship-locations.tsv` is unchanged.
- Game: **shipped shader list +468 variants and +1,171 pipelines more** (now 12,099 variants and 19,057 pipelines) from the two shader lists @akashraj1988 sent on GitHub (#41 and #42, OWL 1.3.0; 2,592 and 1,762 pipelines). Once their variant numbers are converted to the shipped list's, #41 adds 532 pipelines and #42 646 (7 are in both); the rest are pipelines the list already has, a few of them differing only in bytes the game does not use. Checked offline against the game files: 11,542 identical, 3 identical with another descriptor guess, 0 mismatched, 0 faulted (554 motion-vector shaders cannot be compared offline). Recipes only; `ship-locations.tsv` grew by the 411 rows the new variants need (one more game file, 410 shaders). This is the last list for 1.4.0: lists sent after 2026-12-29 13:15 EST go into OWL 1.5.

- Game: **Intel compatibility** for Intel Arc and Core Ultra graphics (GitHub issue #14: black picture on a
  Core Ultra iGPU). Four switches go around driver paths that may draw nothing on Intel: vertex input without
  dynamic state (`VK_EXT_vertex_input_dynamic_state` not used), rectangles drawn by a geometry shader instead of
  tessellation, R8 / R8G8 sRGB textures and targets the GPU cannot use as sRGB decoded and encoded in the
  shader, and B10G11R11 float vertex attributes read as one 32-bit word and unpacked in the vertex shader (only
  when the GPU cannot fetch them). Launcher Graphics > Compatibility > *Intel compatibility*: Automatic (default,
  on for Intel graphics only), Always, Never; `GOW3_INTEL_COMPAT=auto|on|off`. Each switch alone:
  `GOW3_INTEL_VERTEX_STATIC`, `GOW3_INTEL_RECTLIST_GS`, `GOW3_INTEL_SRGB_DECODE`, `GOW3_INTEL_VERTEX_B10G11R11`
  (1 or 0, over the mode). On GeForce and Radeon nothing changes with Automatic (same pipeline and shader cache
  versions). On Intel the first start rebuilds the shader cache. game.log shows `Intel compatibility:` lines.
  Not tested on Intel hardware yet; the shaders pass `spirv-val` (tests/check_intel_spirv.sh).
  The Intel shader fallbacks have their own bits in the shader cache version (8192 x, above the recompiler
  switches), so "Softer shadow edges" on and an Intel fallback never share a version.
  Fifth switch, **float output guard** (GitHub issue #29: white dots in the main menu on an Arc A750 with the
  first Intel test build): colour exports to float render targets (B10G11R11, 16- and 32-bit float) write 0 for
  NaN and the format's largest value for +-Inf, found from the bits. On with Intel compatibility (Intel only by
  default); `GOW3_INTEL_FLOAT_GUARD=1|0|mark`. *mark* (a test on any GPU) turns a pixel magenta when it exports
  NaN or Inf. `GOW3_INTEL_FORCE_FALLBACKS=1` (test only) runs the sRGB and B10G11R11 shader paths also on a GPU
  that can use those formats. New game.log lines: `Intel compatibility: B10G11R11 vertex attribute unpacked ...`
  (the first shaders that take that path), `Intel compatibility: float output guard ...`, and `Image format: first
  ... image ... needs ... that this GPU lacks` (the first image of each format the GPU cannot use as asked).
- Launcher: **a settings line near the top of game.log** (`Settings: upscaler ..., frame generation ..., SMAA ...,
  HDR ..., Intel compatibility ...`), under the `OWL` version line, so a report shows what the start asked for.

- Game: **AMD Anti-Lag 2** (`VK_AMD_anti_lag`, Radeon RX 5000 or newer; Windows: Adrenalin 24.9.1 or later).
  The game reads input later, closer to when the frame is shown, as NVIDIA Reflex does on GeForce. Off by
  default; launcher Graphics, the Insert menu and the OWL tab (Latency) switch it live; `anti_lag=1` in
  settings.ini or `GOW3_ANTI_LAG=1`. Nothing changes on GeForce or Intel cards. With frame generation only the
  game's own frames are reported to the driver. game.log shows `Anti-Lag 2:` lines (available, on, and every
  30 s how long the driver held the game). Not tested on a Radeon yet.
- Upscaler: **FSR 4.1.2 through AMD's FidelityFX SDK 2.4.0 — UNTESTED ON HARDWARE, experimental.** Written
  without an AMD card; nobody has run it yet, so it may not work. A new launcher choice, *AMD FSR 4.1.2 through
  AMD's SDK (experimental, untested)*, at the end of the upscaler list; **off by default** (Auto never picks it).
  Its *Download* button fetches AMD's own signed `amd_fidelityfx_loader_vk.dll` and `amd_fidelityfx_upscaler_vk.dll`
  (about 36 MB) unchanged from AMD's FidelityFX-SDK repository at the v2.4.0 tag (pinned to its commit), checks
  each file's SHA-256 and saves AMD's licence text beside them as `ffx_sdk\LICENSE-AMD-FidelityFX-SDK.md`. The
  DLLs are not in git or in the release zip. If the files are missing or damaged, fail to load, AMD's SDK offers
  no FSR 4 build for the card or driver, or creating the upscaler fails, the game says why in plain words in
  game.log (`Upscaler: FSR 4.1.2 (AMD SDK) unavailable: ...` and `... off for this session (...); using ...`) and
  uses today's path: FSR 4 (v07) where the card runs it, else FSR 3.1. AMD's DLLs are Windows DLLs: on Linux it
  needs the Windows build under Proton. Unit tests: `tests/test_ffx_sdk.py` (download, hashes, environment) and
  `ffx-sdk-loader-test` (loader and fallback, against fake DLLs). AMD's MIT headers: `gpu/third_party/ffx-sdk`.

- Launcher: **the upscaler texts name XeSS and FSR 4.1.2 too.** The Upscaling section, its quality and
  method help, the Ultrawide help and the SMAA help spoke of FSR and DLSS only. They now say XeSS is Intel's
  upscaler, made for Intel Arc and running on other recent cards through its general (DP4a) path, that Auto
  never picks it (tested on a GeForce RTX 4090, not yet on Arc) and that the game uses FSR 3.1 without
  Intel's libxess.dll; FSR 4.1.2 is labelled experimental and untested, and falls back to FSR 4 without AMD's
  files. "FSR / DLSS quality" is now "Upscaling quality". English and Spanish.
- Game: **HDR output together with frame generation.** Until now HDR output was switched off while frame
  generation was on. Now the game and the generated frames are made in SDR (the only format the DLSS and FSR 3.1
  generators take), and the HDR expansion runs afterwards on the real frame and on every generated frame, so a
  generated frame has the same brightness as the real one. The HUD stays at paper white (the mask comes from the
  real frame and is shared by the generated frames), game.log shows `Frame generation + HDR: on (expand after)`.
  `GOW3_FG_HDR=0` brings back the 1.3 behaviour (HDR off with frame generation). HDR off, or frame generation off,
  behave as before. Costs about 33 MB of video memory per generated frame at 4K.
- Game: **more frame limit choices.** 30, 45, 60, 75, 90, 120, 144, 240, unlimited, plus three that follow the
  monitor: *Monitor refresh*, *Half refresh* and *Just under refresh* (refresh minus refresh^2/3600, for G-Sync and
  FreeSync monitors: 138 at 144 Hz, 59 at 60 Hz). With frame generation the limit still counts frames shown, as in
  1.3. Launcher, Insert menu and the OWL tab list them (EN/ES); settings.ini `fps_limit` takes -1 (refresh),
  -2 (half) and -3 (just under), `GOW3_FPS_LIMIT` takes the words `refresh`, `half`, `under`. No separate cutscene
  cap yet.

- Game: **no more compile stutter on the first camera turn of a level** (GitHub issue #22). About 250 pipelines
  that write motion vectors for DLSS / FSR (and frame generation) were never preloaded: their shaders hold the
  addresses of two buffers, and those can change between sessions, so the warm-up skipped them and the game built
  them the first time the camera turned (110-150 compile waits, 0.5-4 s in one window, at any FOV). The warm-up
  now loads them and points the three address constants at this session's buffers: the shader is the one an
  in-game build would have made (checked on a cache: 73 of 83 copies written by another session became
  byte-identical to this session's after the change; the other 10 had no copy to compare with). Measured on the
  RTX 4090 test PC, 4K DLSS Performance, limit 60, same camera sweep, preload off / on:

  | where | first-turn window mean / p99 / max (ms) | compile waits (time) |
  |---|---|---|
  | chapter 2 (2:2), FOV 100 | 21.08 / 61.2 / 97.1 -> 16.71 / 16.9 / 25.2 | 115 (1261 ms) -> 49 (162 ms) |
  | chapter 2 (2:2), FOV 150 | 19.24 / 55.8 / 95.6 -> 17.27 / 34.0 / 48.8 | 122 (534 ms) -> 55 (48 ms) |
  | chapter 4 (4:1), FOV 150 | 21.83 / 154.6 / 161.7 -> 16.67 / 17.1 / 18.3 | 148 (2039 ms) -> 24 (10 ms) |
  | chapter 2, FOV 150, DLSS frame generation (game at 30) | 36.45 / 161.6 / 194.8 -> 33.40 / 34.1 / 42.5 | 142 (3977 ms) -> 59 (65 ms) |

  Warm-up time is about the same (2.8-4.3 s); peak memory during the warm-up is 0.6-1.0 GiB higher (more
  pipelines kept). What is left on the first turn (76 waits, 70 ms in all, worst 10 ms) are new permutations of
  shaders that are already loaded. Without an upscaler (native, object motion off) nothing changes.
  `GOW3_MOTION_PRELOAD=0` brings back the old behaviour. Not tested: the "load in the background" warm-up mode
  (it still skips these pipelines), any GPU other than the RTX 4090, an identical-frame dump comparison.
- Logs: **`GPU busy:` lines in game.log** every 5 s: how many ms per frame the GPU really works (and the share of
  the time), next to the `Pacing:` lines. Close to the frame time means the graphics card is the limit; well below
  it, the CPU. Two timestamps per command buffer, read back without waiting; on by default, `GOW3_GPU_BUSY=0`
  turns it off. On the test PC (4K DLSS Performance, chapter 2) the GPU works about 7-10 ms of each 16.7 ms frame
  at FOV 100 and 150, so wide FOV is not GPU-bound there.
- Logs: `GOW3_COMPILE_WAIT_LOG=1` prints one `Compile wait:` line per compile wait (shader or pipeline, hashes, ms,
  whether it is a motion-vector variant; first 400). Off by default; for finding what still compiles in play.
- Game: **the GPU threads give up their own cores while other programs fill them** (`GOW3_PIN`, the core pinning
  of 1.0). The game keeps its three GPU-pipeline threads on a core each, but Windows does not keep other programs
  off those cores. When a video encode, a compile or a scan filled one of them, the thread on it could not run
  anywhere else: 23.7-30.5 FPS instead of 60 on the test PC for as long as it lasted. Now a watcher reads four
  times a second how much of each of the three cores other programs take (the processors' idle cycles against the
  thread's own). When a core is full twice in a row (5% of one logical CPU or less idle, 95% or more of it other
  programs'), the pins are let go and Windows may place every thread anywhere. While let go, the game looks every
  5 to 30 s: for a third of a second all its threads stay off the three cores, and if a GPU thread fits there
  again, the pins are set. `Threads: other programs fill a core of the GPU threads ...` and `Threads: the GPU
  threads have their own cores again ...` in game.log say when; a `Thread pinning:` line follows each
  `Frame stats:` line. Measured on the Ryzen 7 5800X3D / RTX 4090 test PC, chapter 2 (2:2), FOV 150, 1080p
  native, limit 60, one run each:

  | other programs | pins always held (before) | now |
  |---|---|---|
  | none | 60 FPS | 60.0 FPS, pins held for all 169 s (menu and level load too) |
  | one busy process on a second hardware thread | 59.3-60.0 FPS | 59.5-60.0 FPS, pins held: nothing to gain |
  | 4 busy processes on two of the cores | 23.7-30.5 FPS | 56.5 FPS for the first 5 s, then 59.0-60.0 |
  | 16 busy processes on all CPUs | 27.5-29.6 FPS, frames up to 130 ms | 50.7-52.1 FPS, frames up to 29 ms |

  In the last case the pins were back about 6 s after the processes ended. `GOW3_PIN=hold` keeps the pins whatever
  happens (the old behaviour), `GOW3_PIN=0` never pins. After a load ends the pins come back at the next look, up
  to 30 s later; a look costs at most one slow frame (34.5 ms in one of three measured). Not tested: any other
  CPU (none without a second hardware thread per core, none with E-cores), more than one run per case.

## OWL 1.3.0 (2026-12-22)

Not tested (nobody has run these on real hardware): a PC where the launcher window really stays black, a real
4 GB, 6 GB or 8 GB graphics card, an AMD or Intel card, an RTX 50 card (3x and 4x frames generated), real HDR
together with frame generation, Windows 10, a PC with 8 GB of RAM (not supported), The Divide. Everything
measured here was measured on one PC (RTX 4090, 32 GB RAM, Windows 11); smaller PCs were simulated.

- Game: **OWL's settings inside the game's own Options menu** (an *OWL* tab in the main-menu Settings and in the
  pause menu's Options, drawn in the game's style). Every launcher setting that can change while playing has a page
  there; changes are live and saved to settings.ini with every other key kept. **On by default**; the launcher's
  *OWL tab in the game's Options* switch turns it off. Checked in the game from the main menu Settings; the pause
  menu is covered by the final QA of this release.
- Launcher: **Go back to OWL 1.2.0** (Advanced > Previous version, both looks, EN/ES). It installs 1.2.0 in a NEW
  folder next to this one (this folder is not changed), copies saves, backups, screenshots and trophy progress, and
  keeps your 1.2.0 settings from before the update. It shows the exact file (KillzoneShadowFall-OWL-1.2.0-windows.zip,
  114.1 MB, checked against its SHA-256) and downloads nothing until you click *Download and install*; or pick a zip
  you already have.
- Upscaler: **Intel XeSS works out of the box.** The zip ships Intel's own `libxess.dll` (from the XeSS SDK
  3.0.2, XeSS super resolution 2.0.2.68, signed by Intel, unmodified) in `bin\`, with Intel's licence and
  third-party notices in `licenses\` (`LICENSE-XeSS.txt`, `XeSS-third-party-programs.txt`). "Intel XeSS" in
  the launcher's upscaler list is no longer greyed out; it still is, with the reason, when the file is
  missing, cut short, or Microsoft's Visual C++ Redistributable (x64), which Intel's DLL needs, is not
  installed. On an Intel Arc card the help suggests trying XeSS; Auto's pick does not change (XeSS is not
  tested on Arc). No XeSS frame generation: Intel's SDK has it for DirectX 12 only (OWL runs on Vulkan).
  Unit tests in `tests/test_xess.py`; design and licence notes in `owl-tools/research/XESS-DESIGN.md`.
- Game: **the start of a level no longer stalls as long** (F2). The first frame of gameplay created the upload
  (staging) buffers on the spot; they are now filled during the loading screen. Same flights on an RTX 4090 +
  Ryzen 7 5800X3D, 1080p, 3 runs each: worst frame at the start of chapter 2 **766-825 ms before, 295-328 ms after**;
  chapter 5 **527-586 ms before, 264-376 ms after**; staging creation time 437-658 ms before, 74-143 ms after. The
  stream copies (F3a) are split across the copy threads from 1 MiB, which halves their share of the GPU thread
  (about 2.4 % to 1.4 %). The rest of the flights is unchanged within noise. Not measured: 8 GB cards, 16 GB RAM
  PCs, AMD/Intel, weaker CPUs. Later: 64 MiB prewarm blocks for the large first-frame copies and the buffer
  arena in 16 MiB slabs.
- Game: frame generation no longer flips between idle and live every 60 frames in menus at an Unlimited FPS
  limit, and frame generation that makes no frames no longer halves the FPS limit.
- Game: **Low VRAM mode also applies on Auto for real 2-3 GB cards** (GOW3_LOW_VRAM_MODE=off means off); the
  texture cache counts what a reduced image keeps on the device. Simulated cards only.
- Game + launcher: **button prompts follow the pad you use.** Automatic picks by pad family (DualShock 4 = the game's own
  PS4 icons, DualSense = the DualSense look, Switch and Switch 2 pads = Nintendo letters with A/B and X/Y where a
  Nintendo pad prints them, Xbox, Steam Controller/Deck and other pads = the Xbox set). You can also force
  Keyboard and mouse, PS4, Xbox, DualSense or Nintendo (launcher Controller page; in game Controls). All the PC art
  is drawn by OWL in code (no copied images, no logos). Checked in game in every set: the main menu legend and
  tabs, Options and its Controller tab, and the pause menu and its tabs. Also drawn now: the menus' small touchpad
  image, the arrow keys as arrows on the keyboard, and the HUD's stick hints (not yet seen in game: the chapter 2
  save shows none). A screen keeps the icons it was opened with until it is opened again after switching sets.
  The Controller page shows a picture of your pad (our own vector art) and lights the button of the binding you
  point at. Not tested: the touchpad-swipe tutorial hints and most real pads; checked with test stand-ins, unit tests
  and in-game screenshots of every set.
- Launcher: hardening of the settings files, saves, privacy of shared files and DLC folders with long paths; the
  shader warm-up note.
- Game: **shadPS4 catch-up (safe set)**: 38 upstream video-core fixes (29 shader recompiler fixes, 5 command
  processor/queue fixes, 4 buffer and sparse-memory fixes). Gates: all 9,274 shipped variants still rebuild with the
  same identity (9,274 of 9,274 keys match), every module passes spirv-val for an NVIDIA, an AMD and an Intel profile
  (9,120 modules each, 0 failed), and 8 scripted game runs (chapters 2 and 8, 1080p and 720p) held 60 FPS with no
  new error lines. The batch that changes shader output (B3) is not in this release.
- Fixed: the launcher's video memory budget was lost after quitting from the in-game menu (Exit game, Apply and
  restart, closing the Insert menu after a change): the game's save of its settings left it out, so the next
  launch used Auto.
- DualSense (all optional, defaults unchanged): **adaptive triggers can follow the weapon in your hands.**
  Launcher Controller > DualSense and in-game Controls > Trigger feel: "Even (every weapon)" (as before) or
  "Per weapon". Per weapon gives single-shot guns (pistol, sniper) a short break, shotguns and launchers a
  heavy wall, automatics a light pull that buzzes in step with the shots while you fire, beams a soft
  buzz, and L2 a light pull for aiming; the Adaptive triggers level (Light/Medium/Strong) scales all of
  it, Off turns everything off. The weapon is read when you fire (a read-only hook on the game's shot,
  player shots only, found by signature; nothing the game does is changed): its class name, weapon id,
  magazine and charge time pick the feel, and the first pulls learn single shot or automatic. Keys
  `adaptive_trigger_style` (even/weapon), env `GOW3_ADAPTIVE_TRIGGER_STYLE`.
- DualSense: **the five player lights under the touchpad can show the magazine or your health** (Player
  number / Ammo / Health; key `player_lights`, env `GOW3_PLAYER_LIGHTS`, default Player number = unchanged).
  Health uses the game's own light-bar gauge (green at full health, red when low; the PS4 game already
  drives the light bar from health). The player number comes back when you switch to it and when the game
  closes. `GOW3_DUALSENSE_LOG=1` prints every DualSense packet. Trigger modes after Nielk1's
  TriggerEffectGenerator (MIT), player-light bits after SDL (zlib). Unit test `tests/test_pad_weapon.c`;
  research in `owl-tools/research/DUALSENSE-DEEP.md`.

- Upscaler: **motion vectors now include the camera jitter** (#95). Killzone's velocity buffer leaves out
  the current frame's sub-pixel jitter; OWL now adds it back before the upscaler reads it. Measured with
  DLSS (performance) on an RTX 4090, scripted camera turns, 5-10 recorded takes per setting, medians,
  lower is better: with frame generation on, the unevenness of the turn went from 0.027 to 0.002 and the
  shimmer of a still image from 1.57 to 0.89; with frame generation off no difference was measured
  (0.027 vs 0.029 and 1.30 vs 1.32). Tested on NVIDIA only. GOW3_VELOCITY_JITTER_FIX=0 brings back the old
  behaviour.

- Launcher + game: **choose where the shader cache and the saves live** (Advanced > Storage). Pick a folder on another drive; OWL makes its own sub-folder in it (OWL-shader-cache / OWL-saves), copies your data, checks the copy and only then switches. The old folder is never deleted; a half-done move can be resumed; network folders, game folders and paths the game cannot read are refused; an unplugged drive falls back to the default folder with a visible warning. Nothing changes unless you choose a folder. Saves folder = saves, backups, screenshots, trophy progress.

- Launcher: **Check my setup > Create support file.** One click builds ONE zip (OWL-support-DATE-TIME.zip, on the
  Desktop or in the OWL folder, and opens that folder) with the logs of the last two runs (last 5 MB of each),
  settings.ini, launcher.json, the Check my setup report, the shader cache status and a MANIFEST.txt, for the
  GitHub issue. "See what's sent" opens the exact files first. Made on your PC only, never sent by OWL; your
  Windows user name and PC name read <user> and <pc>; no saves, screenshots, game files or trophy key.
- Game: **the pipeline warm-up no longer eats the memory the game needs afterwards** (issue #5: GTX 1070, 16 GB
  RAM, "cannot create 5632 MiB of guest memory (error 1450)" right after the shader build). The warm-up kept
  every pipeline it built alive in the driver: with the shipped list (10,216 pipelines) that was up to 28 GiB
  of commit on the test PC (private bytes; the "peak process memory" line only shows the working set). Now it
  reads free commit and RAM while it works: pipelines it builds when little is free only fill the driver's
  pipeline cache (the game builds them from it in milliseconds when it needs them) and are not kept; threads
  go down with free RAM; on a PC with under 12 GB of free commit at the start there is no seed and no
  preload ("Warm-up: low memory mode", shaders compile when needed, never a crash). A PC with plenty of
  memory keeps what it kept before, until 14 GB of commit are left. game.log shows "Warm-up memory ..." per phase.
  `GOW3_WARMUP_MEMORY=off|low` and `GOW3_WARMUP_KEEP=all|none` override (tests).
- Game, low memory (issue #5, error 1450): **when Windows has little free memory, the game now commits its
  guest memory as it allocates it** instead of all 5632 MiB at start. Windows charged the whole pool to RAM +
  page file at once, whether the game used it or not (Killzone maps only 288 of the 1024 MiB flexible
  span). With less than 6 GiB of free commit beyond the pool, or when Windows refuses the section twice, the
  game creates it as a reserve section and commits each range as the game allocates it (game.log says "guest
  memory is committed as the game allocates it" and counts every 512 MiB). If a later commit is refused, the
  game gets a normal "out of memory" answer for that allocation, with the numbers in errors.log, instead of
  failing before the title. PCs with room are unchanged (all at once, as before). `GOW3_LAZY_COMMIT=1` or `0`
  forces it. Measured: a 64 MiB allocation charges +86 MiB of commit on demand, +5654 MiB all at once;
  `GOW3_TEST_POOL_FAIL` is now 1 = retry works, 2 = falls back to commit on demand, 3 = clean exit 21.
- Game, low memory: **the host staging buffers stop growing when Windows has under 2 GiB of free commit.** The
  upload rings added a 16 MiB block whenever the GPU still held the others (1.9 GiB in the chapter 2 level
  load) and gave them back after 50 s idle. Below the threshold the ring now waits for its oldest block and
  trims after 2 s with 64 MiB kept; game.log says "Low free memory". PCs with room are unchanged.
  `GOW3_HOST_LOW_MB=N` sets the threshold (0 off, 100000 forces it for testing).
- Tools: `tools\commit_limit.py` (emulates a smaller Windows commit limit to test 16 GB / 8 GB PCs) and
  `tools\ram_trace.ps1` (logs commit, working set and peaks of the game's processes every few seconds).

- Game: **frame generation shows its generated frames again when HDR output is on** (reports: RTX 4080 SUPER,
  RTX 5080, issue #11). With DLSS or FSR 3.1 frame generation on, nothing was generated and the Pacing line
  showed as many presents as game frames: the frame generator was skipped whenever HDR output was on,
  because generated frames are SDR, and nothing said so. Now frame generation wins: HDR output is switched
  off while it is on (game.log says "HDR output is off while frame generation is on", the Insert menu and the
  launcher say it too) and comes back when frame generation is turned off. Real HDR together with frame
  generation is a later piece of work. Measured on an RTX 4090, chapter 2, 144 Hz display: presents are
  exactly 2.00 per game frame with DLSS and with FSR 3.1 frame generation.
- Game: **the frame rate limit now counts the frames you see** while frame generation is on. A limit of 120
  with 2x frame generation runs the game at 60 and shows 120; a limit of 60 runs the game at 30 (with 3x
  or 4x, a third or a quarter). Before, the limit counted game frames, so a 60 limit with frame generation
  silently showed up to 120 FPS and a display-capped limit added jitter. With no limit, the display's
  refresh rate is the cap (a little under it, for the display's own timing). The Pacing line in game.log now
  ends each frame-generation window with "(N shown per game frame)".
- Launcher and Insert menu: **Frames generated** (2x / 3x / 4x) next to Frame generation, for DLSS. Only a
  GeForce RTX 50 (DLSS multi frame generation) offers more than 2x; on any other card the row shows 2x and
  is greyed. Not tested above 2x: no RTX 50 card was available. Changing it in the Insert menu applies at
  once and is kept by the launcher.
- Game: the Insert menu's Frame generation list offered "DLSS" on cards that cannot generate frames (its
  check on the card's limit was off by one); it now offers it only where DLSS frame generation is available.
- Launcher, Check my setup: **add-ons (DLC) check.** It lists the add-ons found (name and type: maps, co-op,
  unlocks) and warns about a DLC folder that is missing or empty, add-ons from another region or game
  (ignored), an incomplete pack (its info file is there but its data is missing, empty or has 0-byte
  files) and the same pack found twice. With co-op add-ons it says co-op (Intercept) is played online. With
  no DLC folders it says so as information only, not a warning.
- Launcher, Check my setup: **languages of your copy**, each complete or incomplete (a language counts only
  if it has assets_description.defaultsp_defaultsp_speech.core, as in 1.2), and a **warning when the saved
  game language is incomplete or not in your copy** (OWL then uses another one). Not detected: the language
  stored in the game's own profile (save data); an existing save keeps it, and the warning says to try a new
  profile if the game closes at the start.
- Launcher, Check my setup: for a copy from another region (not CUSA00190), **OWL's game features are
  searched in that copy's eboot.bin** (mouse look, FOV, aim settings, level of detail, free camera,
  cheats) and any that are not found are named, with a note that the rest of the game works. The signatures come
  from the game code itself (`tools/make_hook_table.py` writes `launcher/data/hook_signatures.json`; a test
  fails when it is out of date). Tested on the US copy only: no other region's eboot.bin was available.
- Check my setup lists several lines in one item now (the item text keeps its line breaks).
- Game, **"cannot create 5632 MiB of guest memory (error 1450)"** (issue #5, GTX 1070 PC: the game closed right after
  the shader warm-up and the launcher said "code 3"). Windows refuses the game's memory when RAM + page file
  (the "commit") are too small at that moment. Four small changes, none of which can create memory a PC lacks:
  the game now **waits 2 s and asks once more** (Windows may be growing the page file; game.log says it retried);
  if it still fails it **flushes the logs and ends with exit code 21** (before, the teardown crashed in ntdll and
  showed as code 3); the launcher then **explains it in plain words with click-only steps** (turn on the
  automatically managed page file, close other programs); and **game.log starts with a `Memory:` line** (RAM,
  commit limit and free commit, page file size, pool needed) so the next report has the facts. Testing switch:
  `GOW3_TEST_POOL_FAIL=n` makes the first n attempts fail (1 shows the retry, 2 the fall-back to memory on demand, 3 the clean exit).
- Launcher, Check my setup and before PLAY: a new **Windows virtual memory** item compares the free commit (RAM +
  page file) with what the game needs, and the free space of the Windows drive when the page file would have to
  grow. It is a warning only: PLAY always works.
- Game: **a much fuller shipped shader list** (fewer stutters the first time a level shows something new). The
  list now holds 9,433 shader variants and 12,156 pipelines (was 3,662 and 3,467), made from the lists
  players sent on GitHub (issues #6 to #18 and #20) plus the developer's own runs, including a sweep of every
  section of all ten chapters. Recipes only: hashes, offsets and
  pipeline settings, no game code and no compiled shaders; the file is 753 KB (and 196 KB of locations). It applies to a new or cleared
  shader cache (Launcher > Clear shader cache; the first start then builds them once, about 1 minute on an
  RTX 4090). A cache seeded by an older list picks up what the new list adds, once, on the first start
  after an update (about 30 s to read the game files, with the same progress as the first seed): only the
  missing shaders and pipelines are written, nothing the player's cache has is changed or removed, and the
  second start does nothing. Players' lists are now merged by program and
  shader settings, not by the numbers each game gave its variants, so two players' copies of the same shader
  count once and the game no longer logs "Cached permutation ... conflicts". One list (game version 01.00, not
  01.81) and some entries whose shaders are not in the game files were left out.
- Game: a shader recipe that came from a player's list (it has no recorded SPIR-V hash) is now rebuilt without
  comparing, also on a PC like the developer's; before, it was thrown away as "SPIR-V differs".
- Developer tools: **automated chapter runs and a scripted free-camera fly-through** to record shaders for
  every level without waiting for players (`tools/shader_coverage.ps1`, `GOW3_FLY_ROUTE`, `GOW3_FLY_RECORD`,
  `scripts/shader_cache_export.py`; see `docs/shader-coverage.md`). `scripts/shader_list_import.py` can now
  drop recipes whose shaders are not in the game files and extend `warmup/ship-locations.tsv`.
- Render resolution **720p** is back for low-end graphics cards (a GTX 980M player ran out of video memory
  in The Divide). It is the game's own 1280 x 720 patch (Lesca's, the only classic resolution patch kept):
  launcher Display > Render resolution > 720p. The game draws at 1280 x 720, so it needs less video memory
  and is softer; frame generation is off with it. The bigger classic sizes stay retired (HUD counters,
  zoomed videos), and a saved "Classic" method still becomes DLSS.
  Story videos and the Chapter 2 cutscene fill the whole picture at 720p (the game sized them from the
  1280 x 720 render size but projected them with the fixed 1920 x 1080 menu matrix, so they covered only the
  top left two thirds; the port now stretches that one draw). The in-game Render resolution row shows 1280 x 720.
- Launcher and game, **video memory budget and greyed-out options.** The launcher reads your card's video memory
  (Graphics page: Video memory budget, Auto by default; pick a smaller value if other programs use part of it) and
  greys out options the card probably cannot handle, with the reason next to each ("4K: needs about 8 GB, you
  have 4 GB"). The table is `launcher/data/vram_tiers.json` (Auto preset: Low under 6 GB, Medium from 6 GB, High from
  10 GB, Ultra from 16 GB). On cards of 3 to 5 GB, 1080p and DLSS/FSR 4 stay selectable with a "tight" warning;
  frame generation and 1440p are greyed under 5 GB, 4K under 7.5 GB, texture pack Balanced under 7.5 GB and Best
  under 12 GB. The game uses the budget too (`GOW3_VRAM_BUDGET_MB`): the texture cache and the staging buffers
  stay under it. Measured only in simulation on the RTX 4090 (a cap that makes it behave like a smaller card):
  chapter 2 held 60 FPS at 1080p with about 3.5 GB free; under 3 GB it fails. **No real 4 GB card has been
  tested**, and The Divide (issue #9) was not tried. 720p does not save video memory.
- Launcher, Check my setup and next to Play: a note when the free memory makes the shader warm-up lighter or
  skipped (see the first item of this release).
- Check my setup now lists the processor (name, cores and threads), the RAM and the free virtual memory; game.log
  starts with a "CPU: name, n cores / m threads" line. The FPS log line also shows the 99.9th percentile frame time.
- Game, **issue #19 / RecompLauncher "code 3"**: every `sceKernelLoadStartModule` request is now written to the log
  (the path and where in the game it came from) before it is served, so a log from an affected PC names the file
  the game was asking for. This is a diagnostic, **not a fix**: the crash is not understood yet (it could not be
  reproduced).

- Launcher: **a backup for PCs where the launcher window stays black** (Edge WebView2 problems; reported on an
  RTX 5090 PC on Windows build 26300). The same launcher page now opens in your web browser, served by a small
  server inside the launcher that only listens on 127.0.0.1 and needs a random key for every request. It
  looks and works the same, including the folder pickers (Windows' own dialogs). It opens by itself when
  WebView2 is missing, when the window never draws its page with GPU drawing already off, or after the window
  was closed twice within seconds without being used (it asks first). By hand: double-click
  **OWL launcher in browser.bat**, or turn on Advanced > Launcher > "Open this launcher in my web browser"
  (`"launcher_browser": true` in `user\launcher.json`, or `KZSF_LAUNCHER_UI=browser`). Closing the tab closes
  the launcher. A window that draws only black while its page runs cannot be detected from inside the page:
  that case relies on the .bat, the switch, or the close-twice offer.
- Launcher: **Turn off overlays** (Graphics > Compatibility, off by default). The game, and only the game,
  starts with `VK_LOADER_LAYERS_DISABLE=~implicit~`, which switches off implicit Vulkan layers such as
  ReShade, RivaTuner and recorder hooks (the black screen on Intel Arc with a leftover ReShade layer). Check my
  setup now mentions it when it finds those layers.

- Game: a clearer error when the game is handed an unreadable module path. `sceKernelLoadStartModule` and
  `sceKernelDlsym` now check the text pointer the game passes before reading it. A pointer that cannot be read
  logs "Runtime: sceKernelLoadStartModule called with an unreadable path pointer ..." (game.log and errors.log,
  with the address in the game it came from) and the call fails with an error code, instead of the game
  closing in the C library (the "error 3" at launch that a RecompLauncher user reported). This is a
  diagnostic: it does not find out why the game passed a bad pointer, the next log will.
- Game: fewer "out of graphics memory" crashes on 8 GB cards while a level loads (issue #18, RX 9060 XT).
  The graphics-memory staging buffers used for texture copies grew without limit during a level load (1.9 GB
  on the test PC); near the memory budget they now wait for the oldest one and reuse it. Tested on an RTX 4090
  with the graphics memory capped to a simulated 8 GB card (new test switch `GOW3_VRAM_LIMIT_MB`): chapter 2
  loads with 5000 and 4400 MiB, where it crashed before. Not yet tested on a real AMD or 8 GB card. A card
  with 4 GB or less (issue #9) still runs out. The log line for a failed graphics allocation now names the
  memory type, and the "system memory" fallback of the buffer arena only counts when it really is system memory.

## OWL 1.2.0 (2026-12-16)

- Launcher: **Help make OWL smoother**. The first time you press Play, the launcher asks if it may prepare a
  list of the shader IDs your game built (no personal data, no game files, no screenshots). If you say yes,
  the Home page shows how many shader pipelines your game has built that OWL's own list doesn't have yet, and
  you can send them on GitHub (the launcher prepares the file and opens the form), so the next release
  pre-builds them and everyone gets fewer stutters. **See what's sent** opens the exact list in Notepad first.
  Nothing is ever sent by itself. You can change your answer in
  Advanced, Maintenance.

- Launcher: a **120 FPS** frame rate limit, between 60 and 144, as in the in-game menu (Insert).
  Like 144 / 240 / unlimited it is experimental and needs a restart. A limit of 120 chosen in the
  game is no longer reset to the default when the launcher opens. Not tested in game.

- Aiming options, separately for mouse and keyboard and for the controller (launcher Controls and
  the in-game menu, Mouse & keyboard and Controller tabs; live):
  - **Turn smoothing**: the game eases every turn in, like a thumbstick, so quick mouse flicks
    turned less than the hand moved (issue #3). Off by default for the mouse (1:1 turns), on for
    the controller (as on PS4).
  - **Aim assist**: the game's slowdown and tracking near enemies. Off by default for the mouse, on
    for the controller. One switch covers both; zoom-snap is not affected.
  - **Aim-down-sights sensitivity** (20-300 %, default 100 %): mouse or stick sensitivity while
    aiming (right mouse button / L2, whatever it is bound to).
  - **Sprint turn speed** (100-500 %, default 100 % = the game's own): turning while sprinting.
  The ramp, aim assist and sprint turn hooks are adapted from pearlxcore's Killzone Shadow Fall PC
  port ([pearlxcore/KillzoneShadowFall-PC](https://github.com/pearlxcore/KillzoneShadowFall-PC),
  GPL-2.0-or-later: `src/kzsf_aim_controls_win.h`, `src/kzsf_sprint_turn_win.h`); the
  aim-down-sights setting follows the same idea in their port. Thanks, pearlxcore.

- Launcher: a Trophies page. The trophy key card moves from Home to a new Trophies page, with a format
  example, a link to where to get the key (shadPS4's wiki) and the key state. Below it, your own trophies are
  read from your `trophy00.trp` (the update's first): with a working key, sections Platinum, Gold, Silver and
  Bronze with names, descriptions, earned dates, and hidden and DLC trophies; without one, a grid of icons
  numbered #N. Earned ones in colour, the rest greyed. Names and icons are kept in memory only; just the
  public Communication ID is cached on disk, as the game does. Also fixes the Communication ID file to
  sit in `user/ps4/trophy`, like the game's. Not tested in game.

- Radeon RX 5000/6000: the Auto graphics preset now plays at native rendering (no FSR 3.1 upscaling,
  frame generation off), because Lesca's v0.8.1 still loses the graphics card ("device lost", error 23) with
  FSR 3.1 and FSR frame generation on those cards (his issues #102, #107, #41, #68, #73, #80). Check my
  setup warns when one of them has FSR 3.1 upscaling or frame generation chosen, with a button to switch
  to native rendering. RX 7000 keeps FSR 3.1, RX 9000 keeps FSR 4, GeForce RTX keeps DLSS. A workaround,
  not the fix. Multiplayer rooms still use FSR as anti-aliasing. Not tested in game.

- A game language counts only when its `localcachepink/lumps/<language>` folder holds
  `assets_description.defaultsp_defaultsp_speech.core` (or its `.core.patch`, in the game or the update
  folder). The European release (CUSA00002) stops at the start of the campaign without that file; Auto and
  the Game language list now skip such languages, a saved incomplete one falls back like Auto, and Check my
  setup names the incomplete languages (Lesca's issues #47, #53, #108). Not tested in game.

- The launcher and Check my setup read "already 01.81" from the files when `param.sfo` says otherwise: a
  merged dump that kept the 1.00 `param.sfo` no longer asks for the update (Lesca's issue #114). The
  partial-update warning appears only when the update's content is really absent (no `.core.patch` lumps and
  `eboot.bin` is not the 01.81 one), no longer merely when `sce_discmap_patch.plt` is missing, which some
  merge tools never write. Not tested in game.

- Keypad keys in the on-screen button prompts (Lesca issue #112): a prompt bound to a keypad key
  ("Keypad 8", "Keypad +", ...) kept the PlayStation icon, because SDL names those keys with more
  than the 8 characters a label may have. They now show a short label: `KP0` to `KP9`, `KP+`,
  `KP-`, `KP*`, `KP/` and `KP.`. The label font gains `+`, `*` and `/` for that. Keypad Enter still
  shows ENTER; other keypad keys (`=`, `,`, `00`...) keep the PlayStation icon. Unit test in
  `tests/test_pad.c` (which keys give which label, and that the font draws every character).

- Button prompts follow a rebind at once (Lesca issue #112): after a key or button is changed in the
  Insert menu, the on-screen key icons and menu legends show the new key without a restart (they kept
  the old key until then). Each prompt copy is drawn again on its next use, into a new texture that the
  icons already on screen switch to. Unit test in `tests/test_pad.c`. Not tested in game.
  Not tested in game.

- The Hong Kong / Asia release (CUSA00065, Traditional Chinese) is accepted as an untested region, like
  Europe, Latin America and Japan: the launcher, Check my setup, the save copy and the patch file's title
  list know it (Lesca's issues #22, #58, #71, #121). The built-in patches were written against the US
  release (CUSA00190), so on other regions they may not be found. Not tested in game.

- Tidying, nothing changes in the game: startup no longer asks for the texture fix and frame rate
  patches Killzone does not have (two "skipped" lines gone from every game log), and code, imports
  and developer scripts that nothing used are removed.

- Killzone has no frame rate patch, so the "Engine frame rate" setting and its code are gone (the
  menu already hid it; an old `engine_fps` line in settings.ini is ignored and dropped at the next
  save). The 14 classic resolution patches, which the launcher stopped applying in OWL 1.0, are gone
  from the patch file with the code that chose between them; the "Scene memory" patches that
  ultrawide scenes use stay (regenerated from the game file: identical).

- Removed eight developer-only trace switches nobody uses: `GOW3_TRACE_MAP`, `GOW3_TRACE_SEMA`,
  `GOW3_FONT_TRACE`, `GOW3_MOD_TRACE`, `GOW3_AUDIO_STATS`, `GOW3_AUDIO_DUMP`, `GOW3_UI_DEBUG` and
  `GOW3_WARN_META_TEXTURE`. The first few memory and semaphore log lines stay; the rest are no
  longer printable. The ones the flicker and decal investigations use (`GOW3_TRACE_ADDR`,
  `GOW3_TRACE_DEPTH`, `GOW3_DIAG_ADDRS`, `GOW3_STREAMOUT_LOG`, `GOW3_PRESENT_DUMP_*`) and
  `GOW3_LIGHTBAR_LOG` stay.

- The classic (Tk) launcher window and its `Classic launcher.bat` are gone: the launcher is the web
  window only. On a PC where Edge WebView2 is missing or the window cannot open, the launcher now
  says so in a message with the download page instead of opening the old window; the game itself
  does not need WebView2. Also removed: the leftover God of War III readmes and plans in `docs/`,
  the Omega icons, and a few unused functions and texts.

- The developer-only resolution census (`GOW3_RES_CENSUS`) is removed: it needed a resolution patch
  to start, so it could no longer run.

## OWL 1.1.0 (2026-12-14)

- Cleanup of what was left from the God of War III port and never ran on Killzone: the orb and
  damage multipliers and the enemy health bar (their code was never found in Killzone), the
  God of War III patch file, its Windows readme and "Play" launcher, the AppImage scripts and the
  Steam shortcut script. Their settings.ini keys are dropped at the next save.

- First-run shader warm-up from your own game files, on by default: an empty shader cache is filled
  before the game from a shipped list (hashes, offsets and pipeline state, no game code) and then
  precompiled. Tested as a new player (empty OWL and NVIDIA driver caches, RTX card): 3296
  pipelines built before the first frame, about 45 s once. A cache that already holds something is
  left alone. `GOW3_WARMUP_SEED=0` turns it off; `GOW3_WARMUP_VERIFY=1` checks the rebuild against
  your cache. Adapted from Mevlock's first-run warm-up in
  [uncharted_pc](https://github.com/Mevlock/uncharted_pc-dev) (GPL-2.0-or-later).
- Fixed: the startup precompile deleted the cache records of every object-motion pipeline. The
  newest copy of each is now kept.
- DLC: "DLC folders" in the launcher; add-ons found by their param.sfo, reported as installed,
  their folders mounted (map packs, co-op packs, skins and unlocks from the player's own dumps).
- In-game menu (Insert) reorganised: new Image, Sound, Mouse & keyboard and Controller tabs.
- Key and controller-button bindings can be changed in the game menu; they apply at once and are
  the same settings the launcher uses (on-screen key icons can show the old key until a restart).
  The launcher reloads the settings after a game run, so in-game changes are not overwritten.
- DualSense / DualShock 4 light strip: the game's colours, your own colour, or off (menu and
  launcher). `GOW3_LIGHTBAR_LOG=1` logs every colour the game sends.
- Fixed: controller remaps to South/East/West/North or the back paddles were ignored.
- Controller: OWL stick aiming (on by default). The game's own right-stick curve turns 6 deg/s at
  half deflection and 55 at 95%, then jumps to 123 deg/s at the edge (measured with a scripted
  stick, `GOW3_MOUSE_TEST_STICK=1`). The right stick now goes through the same linear look path as
  the mouse: stick sensitivity 20-400% (100% = about 200 deg/s at full tilt) and a response curve
  (1.0 linear to 3.0, 1.6 default). Off restores the game's own curve. In-game menu and launcher.
- Photo mode (F8): free camera on, the world frozen, the HUD hidden; F8 again puts everything
  back.
- Sound output: Auto / Stereo / 7.1 surround. 7.1 sends the game's full 7.1 mix through Windows
  spatial sound (Dolby Atmos for Headphones, Windows Sonic, DTS Headphone:X).
- Frame pacing: frames shown on an even rhythm (flip pacer, adapted from tabnul's pacer in the
  Shadow of the Colossus PC port, GPL-2.0), and no frame cap on loading screens.
- Present mode setting: Auto / VSync (FIFO) / Mailbox / Immediate, live from the Insert menu and
  in the launcher.
- Thread placement on Intel hybrid CPUs: the GPU threads get performance cores of their own
  (before, pinning turned itself off on CPUs like the 14900K). Windows efficiency mode (EcoQoS)
  off and 1 ms timer resolution for the game process (`GOW3_POWER_TWEAKS=0` turns both off).
- Launcher "Check my setup": game files and version/region, paths, driver, Vulkan, VRAM, disk
  space, WebView2, overlays, each with a fix in plain words.
- Launcher "Make bug report" (a zip of logs and settings, user folder paths removed) and a
  benchmark view.
- Launcher auto-undo: when the game ends with an error and the options changed since the last run
  that lasted 60 s, the launcher offers to restore them.
- Launcher: the AI texture pack in use is shown in Current setup.
- RecompLauncher support (`recomplauncher.json`): it installs and updates OWL (OWL's own updates
  are off then), passes your game and update folders, offers the main graphics settings, backs up
  saves, and in Big Picture starts straight into the game. `launcher.log` is still written, and
  game folders with non-Western letters no longer stop the launcher.
- Hardware-report issue form; bug-report forms ask for the right log files.
- Release check script (`packaging/windows/release_check.sh`).
- Tests: the C/C++ tests build and pass on Windows again (new `runtime-test` and `sema-test`
  targets; out-of-date expectations brought up to the current behaviour).

## OWL 1.0.4 (2026-12-13)

- Issue #5 ("error 20", black screen): some PKG extractors leave the system module `dlcldr.prx`
  in the game root; the game loaded it and stopped on an import OWL doesn't provide
  (`4qL3yyKEXoM#dlcldr`). `/app0/dlcldr.prx` is now hidden from the game. The launcher also warns
  when the 01.81 update was only partly copied into the game folder (`sce_discmap_patch.plt` missing).
- Issue #2: files unpacked from a downloaded zip carry Windows' Mark of the Web, and .NET Framework
  then refuses to load the launcher's WebView2 assemblies, so the classic window opened. The
  launcher removes the mark from its own .dll/.pyd/.exe files at start, and `user\launcher.log`
  now gives the actual reason (with the WebView2 Runtime and .NET versions) when it can't.
- Issue #3: measured the view's turn rate under synthetic mouse input (GOW3_MOUSE_TEST): linear up
  to 2000 deg/s, no cap, but 150 ms flicks lost ~20% to the game's turn acceleration ramp. The
  mouse's acceleration factor is now 1000 (was 50): no ramp. Sensitivity range 0.2-10 (was 4).
- Issue #4: new Music setting (0-100%, launcher Advanced > Game and the Insert menu). The game's
  menu stops at 50%; below 100% OWL writes the game's music volume directly (0% = off), at 100%
  the game's own value is restored.
- CUSA00008 (North America) accepted like the other untested regions.

## OWL 1.0.3 (2026-12-12)

- Browse no longer freezes in the launcher's classic window either (issue #2, second report). On PCs
  where the new window can't open (no working Edge WebView2), the classic window opens instead, and
  it ran on a main thread that the check for the new window had made multi-threaded (MTA) by loading
  .NET; there Windows' folder picker can hang. The launcher now sets single-threaded COM (STA) at
  start, before anything loads .NET.
- New `user\launcher.log`: the launcher's own messages, including why the classic window was used.

## OWL 1.0.2 (2026-12-12)

- Launcher no longer freezes on Browse (issue #2): Windows' file and folder dialogs now run on a
  single-threaded (STA) COM thread of their own. They were opened from the launcher's API thread,
  which .NET makes multi-threaded (MTA); there the shell dialog can hang for good on some PCs,
  leaving a busy cursor and no error. Also applies to the online-play connection file dialogs.
  A saved folder that no longer exists is no longer used as the dialog's start folder.

## OWL 1.0.1 (2026-12-11)

- Incomplete game dumps: the launcher now checks the game folder against the 01.81 release's
  stream file names and warns with the number of missing files and what to do (copy the game
  again to a short folder path). Issue #1: a dump missing the 34 stream files with the longest
  names (most likely cut off at Windows' 260-character path limit) made the game retry them
  without end (518,000 failed opens in one session), so the big outdoor areas stuttered and
  some of their textures never loaded.
- Each missing game file is logged once (plus a count every 10,000 failed opens) instead of on
  every retry: that session's log was 100 MB.

## OWL 1.0 (2026-12-11)

### Launcher and in-game menu
- Clearer layout: the old Graphics page is now **Display** (screen, output resolution, frame rate, HDR) and
  **Graphics** (preset, upscaler, image quality, effects). Shorter help text, with the details behind "More".
- HDR output (with its brightness), NVIDIA Reflex and SMAA can now be set in the launcher too, not only in game.
- Home shows the current setup (preset, resolution, upscaler, quality, frame generation, HDR); a row opens its page.
- Plainer names: "Output resolution", "Upscaler", "Upscaling quality"; the upscaler help names the one suggested
  for your graphics card. Out-of-date text about the retired classic method and 720p is gone.
- Advanced → Performance: plain names and one line of help per switch. Multiplayer: numbered steps, bug reports
  go to the OWL GitHub page.
- Graphics presets: Auto / Low / Medium / High / Ultra / Custom at the top of the Graphics page.
  Auto reads the graphics card (nvidia-smi, else the Windows registry): DLSS on GeForce RTX, FSR 4
  on Radeon RX 9000, FSR 3.1 otherwise; Ultra from 16 GB of video memory, High from 10, Medium
  from 6. Ultra = full resolution (DLAA), 16x filtering, texture sharpness 0, detail distance
  300%. Changing one of those options by hand makes the preset Custom. The in-game menu (Image)
  has Low / Medium / High / Ultra buttons.
- Resolution labels: both windows listed five labels for the four sizes left after 720p, so
  each size showed the previous one's name.
- Credits: "OWL 1.0 by Buser, based on Lesca's port v0.8.1" in both launcher windows, the
  README and the bundled readme; the bundled readme describes presets, true 4K and texture packs.

### Image quality
- Texture packs: BC1 files with texconv's legacy "DXT1" header load (504 Best pack files were
  refused), and the builder rejects blank results: the AI upscaler and texconv's GPU encoder can
  return one flat colour without an error when the GPU runs short, which turned the player's gun
  black. Blank results are encoded again on the CPU or resized without the AI.
- Removed the stream-out diagnostics (GOW3_STREAMOUT_DIAG) used to find the bullet-hole bug.
- Removed the old God of War III launcher (gow3_launcher_win.py and its language, asset and Vulkan
  helpers), its package script, the Linux AppImage packaging, the two CI workflows that built them
  and their 17 tests. The Killzone launcher and package_kzsf.sh are unchanged; a Linux build
  around the Killzone launcher comes with the Bazzite step.
- Classic game resolution patch retired (Buser, 2026-12-10). It made the game itself render above
  1080p and broke the HUD counters (half size, wrong place) and zoomed the videos. The launcher no
  longer offers "Classic: game patch" or the 720p size; a saved "patch" method becomes DLSS (which
  falls back to FSR 3.1 by itself), run.py never selects a Resolution Patch, and the in-game
  Render resolution row is information only. True-resolution scenes: FSR / DLSS quality "Full
  resolution (DLAA)".
- True 4K scene (step 20): FSR / DLSS quality "Full resolution (DLAA)" (launcher Graphics, in-game
  Upscaling quality). The 3D scene renders at the output size through the scene-size hook (the
  quality modes' path) with the game's video memory grown by the "Scene memory" patch, while the
  HUD, menus and videos stay on the port's output-size UI path; FSR / DLSS then only anti-alias
  (DLSS 3840x2160 -> 3840x2160). Unlike the classic 4K game patch, the HUD stays right (that
  patch draws ammo and grenade counts half size in the wrong place). Checked at 4K on the chapter
  2 checkpoint: HUD correct, light shafts present, sharper than "Native" (which renders the scene
  at 1080p at a 4K output), no lighting flashes standing still (0.1 flash frames/s, recorded at
  60 fps), no camera-following shadow band in a slow turn. Back to the size a launch started at
  now switches live in the in-game menu.

### Performance
- AI texture pack from the game files (step 16, second part): launcher > Graphics > AI texture
  pack, presets Quick / Balanced / Best (suggested from the graphics card's memory). No
  playthrough: bin\kz_texextract.exe reads the PS4 files (lumps: LZ4 blocks; texture records give
  size, format, sRGB flag and where the large levels sit in the .corestream files), undoes the
  PS4 8x8-block tiling and writes each texture's top level under the key the port computes in
  game (95% of the keys recorded at the chapter 2 checkpoint match; ~14,000 textures). The
  launcher downloads texconv (DirectXTex, MIT) and realesrgan-ncnn-vulkan (BSD-3), hash-checked,
  into tools\, then builds into user\texpack\OWL AI pack - <preset> and selects it; stopping and
  pressing Build again continues. build_pack.py: whole batches per upscaler run, the next batch
  decoded while one upscales, encoding on worker threads, BC1 kept as BC1 (half the size of BC7;
  the pack loader now takes BC1), flat and normal-map-looking textures skipped; Best also
  enlarges surface and material maps 2x with a plain cubic resize (values kept, no AI).
  ~1.5-2.5 s per colour texture on an RTX 4090 (was 5.7 s).
- Texture packs (step 16, first part): Insert menu > Image > Textures > Texture pack (off by
  default; packs go in user\texpack\<name>\). Sampled-only bindings of a texture with a pack entry
  read the pack image instead (game memory and files untouched); loads on a worker, only into video
  memory the game leaves free. Ported from The Last Guardian port's loader (tabnul, GPL-2.0+),
  same index format as ps4-texturepack-generator. New for Killzone: GOW3_TEXPACK_DUMP=<dir> writes
  every block-compressed texture the game samples (948 textures / 2.4 GB at the chapter 2
  checkpoint), and tools\texpack\build_pack.py turns a dump into a pack (texconv + Real-ESRGAN
  ncnn, 4x up to 4096 px). Killzone clamps views of textures whose top level has not streamed in
  to LOD >= 1, and that level's memory holds other data (pieces of other textures, noise): such
  views are keyed, dumped and replaced from the first level they may sample (a first pack built
  from level 0 put glowing grids on the gun). Only sRGB colour textures are upscaled by
  default: its plain BC1/BC3 textures include masks and packed normals, which a photo upscaler
  turned into wrong materials (green scope). Not shipped: no pack is included yet.
  Checked with a 281-texture colour pack (3.2 GB on disk) at the chapter 2 checkpoint: gun and HUD
  unchanged, soldier and wall textures slightly crisper; 2.2 GB of video memory, ~3% lower FPS
  (133 vs 137), and a deeper dip while the pack loads at the checkpoint (41 vs 90 FPS for 5 s).
- HDR highlight boost keeps the HUD at paper white when DLSS or FSR runs: the post-process pass
  compares the picture with the HUD-free copy (the one frame generation uses; it is now captured
  for HDR boost too) and does not boost pixels where they differ. 4K DLSS, boost 60%, paper white
  200: HUD white 666 -> 199 nits, scene highlights still up to ~1860 nits. Without an upscaler there
  is no HUD-free copy and the HUD is boosted as before (the menu tooltip says so).
- HDR output: the frame between the game's picture and the screen is now 10-bit in HDR
  (A2B10G10R10, like the HDR swapchain) instead of RGBA8, so the PQ signal is no longer cut to
  8 bits (banding in dark gradients). The post-process pass has a pipeline for each format.
  Measured from 16-bit desktop captures at paper white 200: HUD white 195 -> 199 nits, overlay
  202.8 both (unchanged); distinct levels among dark pixels 8061 -> 10017 (the capture passes
  through Windows' compositor, so this only indicates the change). Frame generation (RGBA8) was
  already off in HDR.
- CPU speed (step 13): about 17-22% higher frame rate. Re-measured with DLSS really on (1080p scene
  -> 4K output, uncapped, 2 alternating runs each): ~102.5 FPS before vs ~120.5 FPS after. The first
  measurement below ran without the upscaler (the launcher settings overrode the 4K test env):
  chapter 2 checkpoint, uncapped by env but at the 144 FPS limit of settings.ini: standing 114 FPS
  before vs 134-136 FPS after, 139 FPS with core pinning; walking 115 vs 134-139; 99th-percentile
  frame time ~11.3 ms vs ~9.6 ms (alternating runs, 2 per variant). Profiling first showed the GPU
  idle ~4 of 9.5 ms per frame and the port's three GPU-pipeline threads (command processor, draw
  recorder, Vulkan recorder) at ~95% CPU: the command processor is the limit, the other two spin
  while waiting. Taken from BlackPope215's fork (cherry-picked, `-x` notes in the commits):
  - GPU-written images kept instead of written back and evicted under memory pressure
    (SpartanPort #1374; the write-back stalled a frame).
  - No draw-pipe drain for memory the GPU never mapped; device-local staging blocks from the start.
  - Pipeline-cache programs on a Windows SRW lock; draw preparation wakes one worker per buffer.
  - Guest threads and rwlocks found in their lists move to the front (`GOW3_REGISTRY_FRONT=0`: old).
  - Dirty register blocks scanned 64 bits at a time.
  - Shader binary info position remembered per frame and recent permutations compared first
    (`GOW3_PARAMS_CACHE=0`, `GOW3_PERM_MRU=0` turn them off).
  - A compile job a draw waits for and no worker has started runs on the waiting thread
    (`GOW3_WAIT_RUNS_JOB=0`: wait as before): shorter shader-compile stalls in new areas.
  - Core pinning: the three GPU-pipeline threads get a physical core each, everything else stays
    off those cores (Windows CPU sets). OWL makes it the default where the CPU has SMT and 6+
    cores; `GOW3_PIN=0` turns it off.
  - Flat per-function profile for chosen threads (`GOW3_PROFILE_FLAT`).
  Checked after the change: lighting-flash metric at the flicker spot 0.00-0.27 flash frames/s (old
  bug ~4/s), bullet-hole decal captures keeping triangles 78 of 148 vs 74 of 141 before, no new
  errors in the log.
- SMAA 1x (Medium: luma edges, threshold 0.1, 8 search steps), written for the port from the
  published algorithm (Jimenez et al. 2012) with the reference area/search lookup textures
  (`gpu/third_party/smaa`, MIT). Image tab -> Sharpening -> Anti-aliasing (SMAA), `smaa` in
  settings.ini, `GOW3_SMAA=0|1`. Off by default. Runs on the game's picture before FSR 1 / RCAS,
  only when no upscaler (DLSS / FSR) runs: those antialias on their own, and the menu says so.
  Measured at the chapter 2 checkpoint, upscaler off, 1080p game image shown at 4K (two
  alternating off/on pairs): pixels with a hard luma step 0.157-0.158% off vs 0.117% on (-26%),
  FPS unchanged within noise (~108-109 both). The game draws its HUD into the picture, so HUD
  text gets slightly softer too.
- Profile-guided build: about 10-13% higher frame rate. The build script already supported
  `GOW3_PGO=generate` / `use`; the profile (`pgo/kzsf.profdata`, from 5 minutes of chapter 2:
  menu, load, standing and walking) is now in place and `bash build.sh` uses it automatically
  (`pgo/` is not in git: keep the file, or delete it for a normal build). Measured with the new
  benchmark logger at the chapter 2 checkpoint, uncapped, NVIDIA card (24 GB): standing 97.0 FPS
  normal vs 105.8-110.0 PGO, walking 100.7-103.9 vs 111.1-115.2; 99th-percentile frame time
  ~13.4 ms vs 11.3-12.3 ms. Retrain after large code changes (functions whose code changed lose
  their profile).
- The profile-guided build crashed at start: NVIDIA's `vkGetPipelineKeyKHR` returns with `rdi`
  zeroed, a register the Win64 ABI says it must keep, and the optimized code kept the key's
  address there. Both calls now go through `GetPipelineKey`, a wrapper that saves and restores
  those registers itself.
- NVIDIA Reflex (VK_NV_low_latency2, written from the Vulkan specification): Image tab ->
  NVIDIA Reflex (Off / On / On + Boost; NVIDIA GPUs only), `reflex` in settings.ini,
  `GOW3_REFLEX=0|1|2`. Off by default. The guest's flip call sleeps until the driver says the
  next frame should start; frames carry Reflex markers and present ids. Measured with the
  driver's own timings (`GOW3_REFLEX_LOG=1`), chapter 2 checkpoint:
  - at a reached 60 FPS limit, latency from frame start to GPU end 53.8-54.2 ms off vs
    31.3-31.9 ms on (5 runs each side), 60 FPS either way; the 99th-percentile frame time rises
    from ~17.3 to ~20.6-21.8 ms (the queue that evened out the port's variable command
    translation is gone). Boost and letting only one limiter pace (tried) did not change that.
  - when the GPU limits the frame rate (144 limit, ~110 FPS) it never sleeps and changes nothing
    (~30 ms either way): most of that latency is the port's GPU thread translating the frame
    (~14 ms), which Reflex cannot shorten.
- HDR output (HDR10 / PQ) of the game's SDR picture: Image tab -> HDR output, HDR paper white
  (80-500 nits, default 200), HDR highlight boost (0-100 %, default 0), HDR peak brightness
  (400-4000 nits, default 1000); settings.ini `hdr_output`, `hdr_paper_white`, `hdr_boost`,
  `hdr_peak`; `GOW3_HDR_OUTPUT` etc. Shown when the display takes HDR10 (turn HDR on in Windows
  first). The picture is decoded with a 2.2 power curve (Windows' own SDR-in-HDR uses the sRGB
  curve, which lifts the blacks), put at the paper white, and with a boost the top quarter
  bends smoothly toward the peak. The game draws its HUD into the picture, so a boost brightens
  the HUD's whites too; that is why it is off by default. The port's own menu and FPS counter
  are converted to PQ at the paper white (its pipeline is rebuilt for the HDR format).
  Frame generation stays off with HDR, as before. Measured from a 16-bit desktop capture
  (scRGB) at the chapter 2 checkpoint, paper white 200: HUD white 195 nits, FPS counter
  203 nits; with a 60 % boost (peak 1000) HUD white 653 nits (expected 680). Same FPS as SDR.
- `GOW3_FPS_LOG=1`: "FPS log:" lines in game.log every 5 s (average FPS, average and
  99th-percentile frame time). Used for the benchmark above.

### Fixes
- One-frame lighting flashes (~3-5/s: a bright frame, a slightly bright one, then a dark one) are
  fixed. The SSAO pass samples a 128x1 table the game writes into recycled per-frame memory. When
  another effect's table had been uploaded at the same address in between, the texture cache's
  "maybe written" check compared memory with its previous check instead of with what it last
  uploaded, declared the image unchanged and kept the other table: the AO came out as 1.0 (no
  occlusion) for that frame. Small images are now compared, all bytes, with their last upload.
  Measured in game: 0-0.4 flash frames/s with the fix, 3.5-4.4 without (toggle bit 59 restores
  the upstream check). Found with read-time input dumps (`GOW3_DIAG_INPUTS`).
  The same fix ends the "flashing light haze near lamps" listed under known issues: in a hazy
  tunnel with lamps (chapter 2) the fix gave 0 flash events in two still 10 s segments, the
  upstream check 26 and 30, most of them around the lamp. The dust specks under lamps are the
  game's own effect (they match a PS4 recording of the same chapter) and are not a bug.
- Guest mip counts are clamped to the image's full mip chain (from upstream shadPS4 pull request
  #5453); "Mip clamp:" log lines name affected textures (none seen in Killzone so far).

### Diagnostics (lighting flicker hunt)
- `GOW3_CAPTURE_DETAIL_PS=<hex>,...`: views (format, mips, swizzle, layout), samplers (raw S#,
  LOD bias) and push data of those pixel shaders' draws in the capture.
- `GOW3_DIAG_INPUTS=1`: also dumps every image those draws sampled, when their pass ends
  (what the pass read, at the time it read it).
- Predication packets are logged ("Predication:" lines, capture events); the port ignores them.
- `GOW3_CAPTURE_FRAMES=N`: one frame-capture trigger records N consecutive frames.
- Capture files list the host image id and flags of every sampled texture, and a
  "TEXTURE CACHE EVENTS" section (CPU writes, re-uploads, new/deleted images, alias copies) per pass.
- `GOW3_DIAG_ADDRS=<hex>,...` limits `GOW3_DIAG_IMAGES` dumps to those targets.
### Performance (from upstream pull request #119 by Arsh Kumar Singh, not merged upstream)
- Kernel semaphores without per-call logging or condition variables.
- Direct memory allocation in one sorted pass; far fewer log lines from the game threads.
- Mutex statistics counted per thread in batches.
- Large stream copies split across the copy threads (`GOW3_KZ_COPY_PARALLEL=0` restores one copy).
- Diagnostics: counts the geometry-shader draws the port cannot do ("Geometry shaders:" log lines).

Each commit keeps its author and records the original commit hash.
`tests/test_sema_stress.c` passed 20 of 20 runs on Windows (Ryzen 7 5800X3D). The PR author's speed
figures have not been reproduced here.

### DLSS
- Render preset selector: Driver default, J, K, L, M. Menu Image > DLSS preset, settings key
  `dlss_preset` (0, 10-13), environment `GOW3_DLSS_PRESET`. Default is unchanged behaviour.

### DualSense
- Optional adaptive triggers (the same even resistance on L2 and R2; an earlier R2 break point did not feel smooth), the same for every weapon.
  Menu Controls > Adaptive triggers, key `adaptive_triggers` (0 off .. 3 strong), default off.
  Released while the menu is open and when the window is closed.
  Packet layout after [SpartanPort](https://github.com/FelipePrado0/SpartanPort) `src/dualsense.h`
  (GPL-2.0-or-later). Unit test `tests/test_pad_dualsense.c`.
- The game's light bar colour now reaches the controller (the call was accepted and ignored).
- Optional gyro aiming, off by default: menu Controls > Gyro aiming (Off / While aiming (L2) /
  Always), Gyro sensitivity 0.2-4, Invert gyro up/down; keys `gyro_aim`, `gyro_sens`, `gyro_invert`
  (env `GOW3_GYRO_AIM`, `_SENS`, `_INVERT`; `GOW3_GYRO_X`/`_Y` scale or flip an axis). The turn rate
  goes into the game's look routine through the direct-mouse path, so mouse look must be on.
  Unit test `tests/test_pad_gyro.c`. Axis signs and the 2 rad/s = full stick scale are first guesses.

### Stream-out (from [BlackPope215's fork](https://github.com/BlackPope215/killzone-shadowfall-pc), after arshkumarsingh's work)
- The geometry-shader stream-out draw the port used to skip now runs through
  `VK_EXT_transform_feedback`, with captures copied back for the CPU. It is **on by default**
  (`GOW3_STREAMOUT=0` turns it off).
- **Bullet holes appear now.** The game tests level triangles against a small box around each
  impact on the GPU (geometry shader `80558465`: flag 0 = touches the box) and its CPU builds the
  decal from the flagged triangles (image+0x3aeb50 / +0x3aeda0 skip any triangle whose flag is not
  0). Every triangle came back unflagged because the decal geometry itself was garbage, thousands
  of metres from its object: pipelines restored from the pipeline cache load their stages in order,
  and the geometry stage of an ES+GS pipeline overwrote the export stage's fetch shader with none,
  so no vertex buffer was bound and the ES read an unfed input. Only a stage that has a fetch shader
  sets it now (`vk_pipeline_serialization.cpp`, `GOW3_SERIALIZED_FETCH_FIX=0` restores the old
  load). A/B on the chapter 2 checkpoint, same scripted route and 10 shots at a tunnel wall: fix on,
  266 of 646 captures keep triangles and the shots leave dark impact marks; old load, 23 of 722 and
  no marks. Whether the marks look exactly as on PS4 is not checked.
- The fence a guest waits on also waits for captures copied back so far (toggle bit 60 restores
  the old timing).
- Diagnostics: `GOW3_STREAMOUT_LOG=N` logs the first N captures with triangles kept, the impact
  box, GPU output bounds and the bounds the CPU expects from guest memory; ES fetch shader, V# and
  the vertex inputs bound for geometry-shader draws.
- 20 commits cherry-picked with `-x` (original hashes recorded). Left out: two logging-only commits
  (8727554, 45c8fbe), unrelated hunks from the fork's other features, and its report document.
- Checked on RTX 4090: builds, loads chapter 2, no "Geometry shaders:" skips, no errors in a short run.
- `tests/test_copy_shader_streamout.cpp` is NOT run: its shared stubs do not compile on Windows
  (`sigjmp_buf`).

### Launcher
- Branded as OWL (window title, header, footer; Lesca credited) and the program is now
  `Killzone Shadow Fall OWL.exe`. The update check reads OWL's own
  releases only (buser2/killzone-shadowfall-owl, `KillzoneShadowFall-OWL-<version>-windows.zip`,
  compared with OWL's version), so the original port's releases can never replace OWL.
- The launcher's PayPal button and the readme's support line go to Buser's PayPal; the Discord
  button and links (the original author's server) are removed, and bug reports point to OWL's
  GitHub issues.

## Building (Windows)
MSYS2 CLANG64 with the packages in `packaging/windows/README.md`, then `bash build.sh`.
- Check out submodules with `core.autocrlf=false`, or the FSR patches do not apply.
- `launcher/kzsf.ico` must exist (made from your own game's icon; never commit it).
- Visual Studio is only needed to rebuild the DLSS bridge.
Tested with clang 23.1.7 and CMake 4.5.1.

## Known issues
- Above 60 FPS, Killzone runs at its own frame rate: there is no frame rate patch to apply (the old "120 FPS
  patch" line was a God of War III leftover). Frame generation works since 1.3.
- Bullet holes don't stay on walls: the impact debris shows, the lasting marks don't. Still open in
  OWL 1.3.
- EU copies (CUSA00002) may still close at the campaign start whatever the language. If yours does,
  please send the game log (launcher Logs button).

## Before publishing
- Commits made on this PC use the neutral identity "OWL fork <owl@localhost>".
- Re-check every borrowed file's licence and credit.
- Do not publish `launcher/kzsf.ico`, NVIDIA DLLs outside their licence terms, or any game data.
