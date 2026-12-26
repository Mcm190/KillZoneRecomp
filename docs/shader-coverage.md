# Shader coverage runs (OWL 1.3, plan row 0b)

Goal: grow the shipped shader list without waiting for players: start every chapter by itself, fly a free
camera through the level with god mode on, then export what the game's cache learned and merge it.
All of it runs on a **test copy** of the port (never a player's or Jan's folder); nothing is pushed or uploaded.

## Pieces

| Piece | What it does |
|---|---|
| `tools/shader_coverage.ps1` | Chapter runs. For each `chapter:section`: restores the copy's saves, sets `cheat_chapters=1`, `cheat_god=1`, windowed, starts the game, brings its window forward before every scripted press (scripted pad input is ignored while the window is in the background), walks title > campaign > Select chapter > chapter, waits for the level, then stays (`-Seconds`) or flies a route (`-Fly`), copies game.log, counts new shader keys, stops the game. A game that dies is started again (`-Retries`, default 2). At the end saves and settings.ini are put back and `recorded.gz` is written. |
| `GOW3_FLY_ROUTE=<file>` | The game flies the free camera by itself (F9 on, route, F9 off). Lines: `seconds right up forward yaw_rate pitch_rate [speed]`. `GOW3_FLY_DELAY` (default 8) seconds after the first camera update. game.log: `Fly route: started` / `finished`. Needs no window focus. |
| `GOW3_FLY_RECORD=<file>` | Writes whatever flies the free camera (keyboard, mouse, pad, a route) in the same format, a segment per quarter second. Fly a level once by hand: F9, WASD/QE/mouse (Shift fast, Ctrl slow), F9. The route replays relative to where the camera started, so record and replay from the same chapter start. |
| `tools/fly_route.py`, `tools/fly-routes/` | Makes a square-spiral route (`survey.route`: 115 s, 3 units/s, stays near the start; `spiral.route`: 10 min, 8 units/s, leaves a small level fast) and a 27 s test route. A blind spiral only covers what is near the start: real per-level routes come from `GOW3_FLY_RECORD`. |
| `scripts/shader_cache_export.py` | The new recipes of a test copy's cache as a list file (`recorded.gz`), the same file the launcher's Share my shader list makes. |
| `scripts/shader_list_import.py` | Validates and merges (see `docs/shader-list-merge-2026-12-20.md`): `--index full-locations.tsv` drops recipes whose shaders are not in the game files, `--locations-out` extends `warmup/ship-locations.tsv`. |

## An overnight run

```powershell
.\tools\shader_coverage.ps1 -GameDir E:\Games\KZSF-build\owl-test-13shaders -Fly tools\fly-routes\survey.route -Out E:\Games\KZSF-build\owl-tools\coverage-overnight
```
Then, with the repo's python (`-I`), merge `recorded.gz` into a new list and extend the locations:
```powershell
python -I scripts\shader_list_import.py <Out>\recorded.gz --out merged.list.gz --index E:\Games\KZSF-build\owl-tools\warmup\full-locations.tsv --locations-out ship-locations.tsv
```
Check the counts, copy both files over `warmup\`, run the tests, and play chapter 2 from a copy with an empty cache
(`user\ps4\cache` deleted) before keeping them.

## Botzone runs (multiplayer maps, no input)

`tools\botzone_sweep.ps1 -GameDir <test copy> -Tiles 1,2,3 -Minutes 4` starts Offline Botzone on one map per
game start with nobody at the controller and no window focus. `GOW3_BOTZONE_AUTO=<tiles>` (comma list of map
tile numbers in the Botzone map grid, 1 = top left; `GOW3_BOTZONE_BOTS` 1-11, default 11) makes the port serve
five menu pages with a timer added (`src/runtime_owl_menu.c`, beside the OWL tab recipe; the game's files are
not changed): the main menu opens Botzone after 20 s, the Botzone page turns on only that tile and starts
(`Create()`, as the Start button), the spawn page readies the player. game.log: `Botzone auto: on ...`,
`... served with its timer`, `Botzone auto: map levels.multi_player.mp_06`; with `GOW3_GUM_TRACE=1` (the script
sets it) every menu page the game opens. The script writes `tiles.tsv` (tile -> map, new shader keys), each
`game.log`, and `recorded.gz` at the end. Unset, nothing changes for players. Run on screen 24-25 Dec 2026 (RTX 4090): with the copy's DLC folders
cleared, tile n is mp_n; all 10 base maps started, spawned and played 4 minutes each with no inactivity kick
(about 5.5 min per map, 56 min in all). Details: `owl-tools/research/BOTZONE-REACH.md`.

## Combat, DLC tiles and the coverage gate (OWL 1.4, branch claude/14-coverage2)

| Piece | What it does |
|---|---|
| `tools/combat_pad.ps1` | A scripted fight through `GOW3_PAD_FILE`, a 27-step loop of about 16 s: fire, aim and fire, turn, move, grenade (R1), weapon swap (a 0.12 s Triangle tap; 0.4 s never switches), reload, OWL (L1), d-pad up, melee, jump. Never Options or the touchpad. Needs the game window in front. |
| `shader_coverage.ps1 -Combat <s>` | After the stay or flight, fights for that long. `-Give all` (or a comma list of campaign weapon names) sets `GOW3_GIVE_WEAPON`: the game gives those guns one by one, `-GiveEvery` s apart (`GOW3_GIVE_EVERY`), each two seconds after a shot; a gun the level has not loaded is refused ("not loaded"). `runs.tsv` holds the cache's key count at each phase (level reached, after the wait, after the stay, after the fight). |
| `botzone_sweep.ps1 -Combat [-PassiveSeconds N]` | Fights during the match (window brought forward); with N, the first N s are passive, so both rates come from one match (`tiles.tsv`: `passive_keys`, `passive_s`). |
| `botzone_sweep.ps1 -SkipMaps mp_01,... ` | DLC tiles: with the copy's DLC folders set the grid grows and the base maps move. A tile whose map is in the list is stopped as soon as it loads (result `skipped`). Every tile -> map seen goes to `grid.tsv` (kept); `-FromGrid` plays the known tiles outside the list; `-StopAfterMinutes` fits a screen block. |
| `tools/coverage_gate.ps1` | The verification gate: each chapter (`-Chapters`) and map (`-Tiles`, or `-Maps` through `-Grid grid.tsv`) on an emptied cache with the list in the copy's `warmup\`. The copy's cache folders are moved to `user\ps4\cache\owl-gate-aside` and back (it refuses to start if that folder is left over). Each run's `recorded.gz` is exactly what the list missed. |
| `tools/coverage_gate.py` | The gate's table: play minutes, pipelines compiled while playing (cache keys gained from the level or spawn on; with an empty cache every listed pipeline was seeded first), per minute, before play, waits, seconds waited, worst wait, skipped draws. |

DLC: the warm-up reads shaders only from the base game folder (`/app0/`), and `full-locations.tsv` indexes only
the base game files, so a DLC map's recipes enter the list only where their shaders are also in the base game;
DLC-only ones are dropped by `shader_list_import.py --index` and need a DLC-aware index and reader first.

### Results (24 to 26 Dec 2026, RTX 4090, test copy, texture pack off)

The test copy's texture pack setting must be 0: the TEXCOVER marker pack paints the menus magenta, the
campaign-page check then misses and the walk starts the prologue (every chapter run of 25 Dec failed so).

New pipelines per source, merged against the owl-1.4 tip list (10,355 V / 13,939 P, 26 Dec 2026), with
`shader_list_import.py --index full-locations.tsv`:

| source | play | new P | new V |
|---|---|---|---|
| 7 DLC Botzone maps (mp_dlc02 to mp_dlc08), 4 min each | 28 min | 58 | 26 (304 V / 332 P dropped: DLC-only shaders) |
| 10 base Botzone maps, gate runs from an empty cache | 21.4 min | 99 | 52 |
| 10 campaign chapters, start section, gate runs | 19.5 min | 20 | 4 |
| one Botzone match on mp_01, passive then fighting | 4 min | 18 | 11 |
| all of them | | 164 | 74 |

Combat against passive, Botzone (mp_01, one match): 6 new keys in the 92 passive seconds (3.9 per minute),
13 more in the 153 s of fighting (5.1 per minute).
Combat against passive, campaign (chapter 2 section 2, on the copy's cache, which already held every run
above, 13,984 keys): 0 new keys in the 90 s stay, 2 in 301 s of fighting (392 steps, 0.4 per minute). The
weapon gives reached the third of the 40 guns (two were already owned). Two earlier tries of this run sent
no input: shader_coverage.ps1's own `$combatSteps` counter overwrote combat_pad.ps1's step table (PowerShell
names ignore case); the table has its own name now and the fight refuses to start without it.

The gate, the branch's own list (10,076 V / 13,168 P), each run from an emptied pipeline and driver cache:

| run | play min | compiles | per min | waits | waited | worst |
|---|---|---|---|---|---|---|
| ch 1 prologue | 1.9 | 1 | 0.5 | 1 | 0.0 s | 4 ms |
| ch 2 behind_enemy_lines | 1.9 | 5 | 2.6 | 1 | 0.0 s | 4 ms |
| ch 3 the_cassandra | 1.9 | 1 | 0.5 | 1 | 0.0 s | 3 ms |
| ch 4 terrorist_attack | 2.0 | 5 | 2.5 | 2 | 0.26 s | 253 ms |
| ch 5 across_the_wall | 1.9 | 3 | 1.6 | 1 | 0.0 s | 4 ms |
| ch 6 escape | 2.0 | 0 | 0.0 | 0 | 0.0 s | 0 ms |
| ch 7 the_spire | 2.0 | 1 | 0.5 | 1 | 0.0 s | 3 ms |
| ch 8 pyrrhus_deep | 1.9 | 8 | 4.2 | 1 | 0.01 s | 5 ms |
| ch 9 pyrrhus_assault | 2.0 | 1 | 0.5 | 1 | 0.0 s | 3 ms |
| ch 10 epilogue | 1.9 | 1 | 0.5 | 1 | 0.0 s | 4 ms |
| 10 chapters | 19.5 | 26 | 1.3 | 10 | 0.27 s | 253 ms |
| 10 base Botzone maps | 21.4 | 201 | 9.4 | 226 | 4.06 s | 747 ms |

The campaign start sections are nearly covered; Botzone is where the list still misses (the b31 list adds
the developer's RADV runs of mp_01 to mp_10, not measured with this gate).

## What the runs do not cover
Later sections of a chapter (only the start section is loaded), cutscenes past the opening one, co-op
and online multiplayer, DLC-only shaders (see above), other languages (subtitles and voice files), and
other GPUs: the gate ran only on an RTX 4090; AMD and Intel depth formats and vertex layouts differ.
Fly-throughs need per-level routes to leave the start area. Players' lists fill the rest.

## Measuring a list (OWL 1.3, second pass)

`tools\shader_ab.ps1` compares shipped lists by what one fixed flight costs, on a fresh cache each time:
the list goes into the test copy's `warmup\`, the cache is emptied, the chapter is started by
`shader_coverage.ps1` and flown with `tools\fly-routes\survey.route` (115 s), and `tools\shader_metric.py`
reads `game.log`:

| Column | Meaning |
|---|---|
| `new_keys_in_play` | pipelines the cache gained during play, beyond what the start-up seed wrote: each one was compiled while playing |
| `waits`, `wait_ms`, `worst_wait_ms` | draws that waited for a compile, the time they waited, the longest wait (the game's own "Shaders:" lines, summed over the flight) |
| `skipped` | draws skipped while compiling |
| `slow_secs` | one-second windows whose 99th percentile frame time is above 25 ms, out of `secs` |
| `p99_max`, `fps_min` | worst 99th percentile and lowest FPS of any window |

`tools\shader_sweep.ps1` starts every section of every chapter (chapter select, right = next section) and
flies a short route in each, so the cache learns more than each chapter's first section.

### Making the chapter select reliable
Three things made the scripted menu walk start the prologue instead of the chapter (found by
`-MenuShots`, a screenshot after each menu step, and `-MenuProbe`, which sends tokens on the campaign page):
the title screen is skipped in some starts (a press meant for it then starts "Start a new Campaign");
a mouse pointer resting on the game window moves the menu's highlight to the row under it; and a press
during a slow transition is lost. The script now looks at the pixels where "Start a new Campaign" is lit
before pressing, parks the pointer in a corner of the primary screen before every press, waits for smooth
frames between steps, and treats a game that loaded the prologue for another chapter as a failed try.

## Which recipes depend on the GPU (audit)
A pipeline recipe holds the game's own values: guest depth and colour formats (`z_format`, `data_format`,
`num_format`), blend and write state, sample counts, the program and permutation hashes of its stages. The
Vulkan formats are resolved when the pipeline is built *here*: `Instance::GetSupportedFormat` for the depth
and colour attachments of the pipeline and, the same function, for the images the game draws into, so a
pipeline and its target cannot disagree on this GPU. The shaders are rebuilt on the player's GPU with the
player's own `Shader::Profile`; the list's profile is only used to decide whether the recorded SPIR-V hashes
can be compared. What is left that depends on the GPU:
* a vertex layout in the key (`vertex_buffer_formats`) on a GPU without dynamic vertex input: such recipes
  are skipped by the seed (counted as "need this GPU's vertex layout");
* a stage whose shader the driver or recompiler cannot build here: the recipe is skipped (counted as "need a
  shader that could not be built here"); a shader that ends the process is left out from then on (`CrashGuard`);
* a pipeline the driver refuses at preload: logged and counted in the preload's "N of M", the draw compiles
  later as before.
The seed prints "pipelines left out: ..." with the three counts. Not tested on AMD or Intel hardware.


## The 1.3 list: sweep, measurements, limits (2026-12-22)

**What shipped.** `warmup/variants.list.gz`: 9,433 shader variants and 12,156 pipelines, 753,246 bytes
compressed (list B before the sweep: 8,464 V / 10,501 P, 660 KB; the 1.2.0 list: 3,662 V / 3,467 P, 276 KB).
`warmup/ship-locations.tsv`: 290 game files, 5,592 shaders, 195,740 bytes. The sweep added 810 variants and
1,476 pipelines (all `recorded.gz` of every sweep and flight merged by `shader_list_import.py` with
`--index full-locations.tsv`: nothing dropped, nothing rejected). Offline check against the game files
(`warmup-build-test`): 9,276 identical, 3 identical with another descriptor guess, 0 spec mismatch,
0 SPIR-V differs, 0 faulted, 108 motion and 46 tessellation variants counted separately.
Issue #20 (an NVIDIA player, 1.2.0, 1,481 V / 1,827 P) was merged afterwards with the same tool and the same
`--index`: 159 new variants and 179 new pipelines (the rest was known; 0 dropped, 0 rejected), 84 new shader
locations; the offline check gained exactly the 159 variants (identical).

**New pipelines per chapter section** (the section sweep, `levels.tsv`; the cache already held list B):

| Chapter (level) | Sections reached | New pipelines per section |
|---|---|---|
| 1 prologue | 0-7 | 8, 38, 0, 4, 0, 0, 0, 0 |
| 2 behind_enemy_lines | 0-1 | 0, 5 |
| 3 the_cassandra | 0-5 | 0, 12, 60, 5, 48, 12 |
| 4 terrorist_attack | 0-3 | 11, 77, 70, 29 |
| 5 across_the_wall | 0-7 | 0, 194, 58, 14, 57, 19, 26, 0 |
| 6 escape | 0-5 | 0, 264, 198, 22, 16, 8 |
| 7 the_spire | 0-7 | 5, 3, 3, 15, 10, 24, 0, 0 |
| 8 pyrrhus_deep | 0-4 | 7, 0, 19, 19, 15 |
| 9 pyrrhus_assault | 0-2 | 0, 11, 13 |
| 10 epilogue | 0-1 | 1, 0 |

**Measured flights** (115 s `survey.route`, empty cache, RTX 4090, `tools\shader_ab.ps1`):

| Chapter, list | Compile waits | Wait total | Slow windows | p99 max | FPS min |
|---|---|---|---|---|---|
| 2, old list A | 220 | 1,373 ms | 1 of 23 | n/a | n/a |
| 2, final list | 1 | 3 ms | 2 of 23 | 28.1 ms | 56.4 |
| 5, old list A | 242 | 2,022 ms | 1 of 23 | 114.7 ms | 49.7 |
| 5, list B (before the sweep) | 3 | 363 ms | 4 of 23 | 33.5 ms | 50.2 |
| 5, final list | 1 | 2 ms | 0 of 23 | 24.0 ms | 58.3 |

The list removes nearly all compile waits. It does not remove every slow second: the slow windows that remain in
list B's flights also occur with every pipeline kept ready, and match texture streaming and re-uploads in
`game.log`, not compiles. Say "fewer compiles", not "smoother".

**Start times** (4090, 32 GB): a fresh cache seeds in about 56 s (38.5 s reading the game files, 17.8 s writing),
then preloads in 19.5 s; a top-up of an older seed takes about 40 s once. Every later start preloads 14-20 s
(the launcher's "Precompile shaders at startup", default on). Warm cache, chapter 5:

| Start mode | Pipeline preload | Waits in the flight | Wait total | p99 (last window) |
|---|---|---|---|---|
| precompile on (default) | 19.7 s, blocking | 1 | 9 ms | 16.8 ms |
| precompile off (`GOW3_PRECOMPILE=0`) | none | 10 | 36 ms | 17.4 ms |

Off starts sooner and costs a few small waits when a pipeline is first drawn (the driver's binary cache answers in
about 1 ms each). Both held 60 FPS.

**What the automation could not reach.** Sections stop where the chapter select repeats the same section, so
chapters 2 (two sections), 9 (three) and 10 (two) may have more that the select never offers; the prologue
stopped at the limit of 8 sections (later ones give 0, they may be repeats of the start). Not covered at all:
combat with enemies (god mode, nobody fights), cutscenes, menus and the pause screen, other routes than the
115 s spiral from each section start, multiplayer and co-op, DLC, non-default settings (HDR, upscalers,
other resolutions). One shader (target 0x221480000, a 320 ms compile wait on list A and list B in chapter 5)
is on the final list through the sweep.

**GPU dependence.** Unchanged from the audit above: every recipe was recorded on an RTX 4090; seeds skip what a
GPU cannot build. 324 pipelines of the final list need a shader that could not be built here on this PC. Not
tested on AMD, Intel or a GTX 1070.
