> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall: the **US version 01.81 (CUSA00190)** is the one I test with. Other regions are welcome to try, but I can't test them (see *Help wanted*).
>
> OWL is free software under the **GNU GPL v2 or later**, like Lesca's port it is built on. All original credits stay.

## OWL 1.4

**En español:** [notas de la versión 1.4.0](https://github.com/buser2/killzone-shadowfall-owl/blob/main/docs/release-notes/OWL-1.4.0.es.md)

Hi, Buser here. Since 1.3 I have worked through the issues you reported and done a lot of work under the hood to improve how the game plays, feels and performs. My goal is to end 2026 with a great game for everyone. And the big new addition: OWL now also runs natively on Linux, with a profile for the Steam Deck (experimental).

1.3.0 came out on December 22. 1.4 is 346 commits later. The short version: fewer pauses the first time you turn the camera, a game that shares the processor when your PC is busy, HDR that no longer switches off with frame generation, a launcher that is easier to find your way in, and two new places to play: a native Linux build and a Steam Deck profile.

Three promises before the list:
- **Every number below comes from a real test**, and says where it ran and how many times:
  - **Measured (my PC)**: GeForce RTX 4090, Ryzen 7 5800X3D, 32 GB RAM, Windows 11.
  - **Measured (Linux PC)**: Bazzite, Radeon RX 9070 XT (Mesa 26.3), Ryzen 7 5800X3D, a 4K TV.
  - **Measured (Deck LCD)**: one Steam Deck LCD, driven over the network. Nobody held it.
  - **Simulated**: my PC held back to act like a smaller one. That proves the code does the right thing. It does **not** prove how a real small card behaves.
  - **Not tested**: nobody has tried it yet.
- **One machine of each kind is still one machine.** Nothing here has run on an AMD or Intel graphics card under Windows, on a real 8 GB or 16 GB graphics card, on a PC with 16 GB of RAM, on an NVIDIA or Intel card under Linux, or on a Steam Deck OLED. The full list is in *Not tested* below.
- **Where a number is missing, I say so** instead of guessing.

---

## 📊 Measured improvements

"Before" is the build just before each fix, which is not always 1.3.0. "1 run each" means one run before and one after.

**Level start with the shader list that ships in 1.4.0.** My PC (RTX 4090), 4K: each cache was used at 1080p first, then at 4K. One run each; two runs of the same list differ by 30–45 ms in the start frame. "The earlier 1.4 list" is the one with 17,593 pipelines, before the last player lists went in.

| What you notice | Before | OWL 1.4 | Where, and how many runs |
|---|---|---|---|
| Chapter 5, the first 4K start: shader compile waits / the start frame / the worst frame of the start | 84 / 475 ms / 1,299 ms | **0 / 191 ms / 191 ms** | before: a build from the 1.3.0 time; after: the earlier 1.4 list (the final list was not run in this start) |
| Chapter 8, the first 4K start: shader compile waits / the start frame | 21 / 582 ms | **0 / 143 ms** with the earlier 1.4 list; **17 (34 ms in all) / 262 ms** with the final list | before: a build from the 1.3.0 time; the final-list start was one of the rare starts that run short of RAM (see *What might still go wrong*) |
| Chapter 6, the first 4K start: shader compile waits / the start frame | 49 (2,183 ms) / 1,309 ms | **0 / 281 ms** | before: the earlier 1.4 list (the 49 waits are shaders that list lacks; Windows maintenance slowed that run's preload); after: the final list |
| Chapter 5, the second 4K start of the same cache: shader compile waits / the start frame | 0 / 170 ms | **5 (109 ms) / 420 ms** | before: the earlier 1.4 list; after: the final list, with another program busy beside it |
| Chapter 5 at 1080p on a new cache: the start frame | 84 ms | **94 and 97 ms** | before: the earlier 1.4 list, 1 run; after: the final list, 2 runs |

What the last player lists add shows in chapter 6: its first 4K start no longer waits for shaders. In chapters 5 and 8 the final list was not faster than the earlier one in these single runs.

| What you notice | Before | OWL 1.4 | Where, and how many runs |
|---|---|---|---|
| Best texture pack at 4K: the game's peak memory | 28.4–29.3 GB | **19.8–20.8 GB** | my PC (RTX 4090, 32 GB RAM) |
| The same: the lowest free memory left for Windows (free commit) | 0.3–0.5 GB | **6.0–6.9 GB** | my PC |
| The same: how much the page file grew | 2–3 GB | **0** | my PC |
| First start after updating from 1.3: shader preparation | a new step in 1.4 | **about 40 s, once; later starts about 7–10 s, depending on the chapter** | my PC, fast SSD, 1 run each, the final zip extracted over a 1.3.0 folder: 43 s at 1080p with a peak of 3,240 MiB, later starts about 9 s |
| Shader preload on later starts, on a cache seeded in an earlier session | 58–65 s | **about 7–10 s, depending on the chapter** (9.1 s in chapter 5 at 4K with the earlier 1.4 list, peak 3.1 GB) | my PC; before: 4K, every run of four test blocks; after: 1 run each |
| First camera turn of a level with DLSS on: worst frame, chapter 2 | 97.1 ms | **25.2 ms** | my PC, 4K DLSS Performance, 1 run each |
| The same in chapter 4 at FOV 150 | 161.7 ms | **18.3 ms** | my PC, 1 run each |
| The same with DLSS frame generation, chapter 2 at FOV 150 | 194.8 ms | **42.5 ms** | my PC, 1 run each |
| Shader pauses in that first turn, chapter 2 | 115 (1,261 ms of waiting) | **49** (162 ms) | my PC, 1 run each |
| First level start on a new shader cache with FSR at 4K: the start frame | 5.3–5.5 s | **336 and 349 ms** | my PC, prologue, 3 runs before, 2 after |
| Heavy scenes at FOV 150, 4K DLSS Performance, 60 limit: time lost waiting for the graphics card | 48–59 ms per second | **3–13 ms** | my PC, run count not recorded |
| The same: the worst frame in chapter 5 | 98 ms | **31 ms** | the same runs |
| Heavy forest at FOV 150: frames over 25 ms in 55 seconds | 37 | **4** | my PC, chapter 2, 1080p, run count not recorded |
| The same scene: frame rate at a 60 limit | 58.2 FPS | **59.7 FPS** | the same runs |
| 4 other busy programs on the game's cores | 23.7–30.5 FPS | **59.0–60.0 FPS** (56.5 in the first 5 seconds) | my PC, chapter 2 at FOV 150, 1 run each |
| 16 other busy programs, every core full | 27.5–29.6 FPS, frames up to 130 ms | **50.7–52.1 FPS**, frames up to 29 ms | my PC, 1 run each |
| Frames shown per game frame with FSR 3.1 frame generation, chapter 1 bedroom | 1.25–1.32 | **2.00** | Linux PC, run count not recorded |
| Shaders that ship with OWL | 9,433 variants, 12,156 pipelines | **12,099 variants, 19,057 pipelines** | counted in the shipped list; how we got it: our own capture flights, plus 14 lists from players |

Each row was measured on one PC, named in the last column; other hardware will differ.

### How we got this, and how you can help

Most of the level-start gain comes from the shader list that ships with OWL. My automated shader capture (flights through the chapters that record every shader the game asks for) was improved and run on more chapters and settings; the level-start numbers above come from those flights. The lists players send show combinations my own flights never see, on other hardware and other settings. Every shader list players sent by 13:15 (US Eastern time) on 29 December 2026 is in this release: 14 lists from 4 players, @Admiralbison (issues #21 and #23), @MonoPhantom (issue #25), @akashraj1988 (issues #30, #33, #34, #37, #41 and #42) and @alinaji97 (issues #32, #35, #36, #38 and #40). Lists sent after that go into 1.5.

| The shipped shader list | 1.3.0 | 1.4.0 |
|---|---|---|
| Shader variants | 9,433 | **12,099** |
| Pipelines (lines in the list) | 12,156 | **19,057** |
| Different pipelines in it | not counted | **18,894** |
| Shader lists from players, sent since 1.3.0 | none | **14 lists from 4 players** |

**Please keep sending your shader lists** so the next update covers even more: in the launcher, turn on **Prepare my shader list**, then send it from Home with **Send with RecompLauncher** or **Send on GitHub**. **See what's sent** shows the exact file first: shader IDs and settings, no personal data and no game files.

---

## 🚀 Smoother

- **The first camera turn of a level no longer stutters** (issue #22). (A *shader* is a small program the graphics card has to build before it can draw something new; building it is what causes the little hitch.) With DLSS, FSR or frame generation on, about 250 shaders that write motion information were never prepared in advance, so the game built them the first time you turned the camera: 110–150 pauses in one go. OWL now loads them during the warm-up. See the table. It costs 0.6–1.0 GiB more memory during the warm-up. **Measured (my PC)**, 1 run each.
- **A new shader cache gets those shaders too**, so your very first level start with an upscaler no longer freezes for seconds. **Measured (my PC)**, prologue, 4K with FSR: the start frame is in the table. If you turn an upscaler on later, OWL adds what is missing once at the next start: 19.9 s (1 run). The level start right after that one-time step still had 143 shader pauses in its first frame (713 ms, 1 run), because those shaders are new to your cache. After that they are there.
- **More shaders ship with OWL**: 12,099 variants and 19,057 pipelines, up from 9,433 and 12,156. They come from my own capture flights through the chapters (most of the new ones are the shaders DLSS and FSR use when a level starts), from the lists players sent (see *Thank you*) and from my own run through the 10 base Botzone maps. Your cache picks up the new ones by itself at the first start after the update. It takes about 40 s, once (43 s on my PC with the final zip). Later starts take about 7–10 s, depending on the chapter.
- **"Share my shader list" now keeps the shaders that upscalers need.** Before, every list sent from a 4K run silently dropped some of them (table below).
- **Heavy scenes at a wide field of view run more evenly** (issue #22). The game used to stop and wait for the graphics card many times per frame in scenes like the chapter 2 forest. **Measured (my PC)**: the time lost in those waits, the worst frame in chapter 5 and the frames over 25 ms in the forest are in the table.
- **Movies no longer run at thousands of frames per second.** With the limit above 60 or off, movies and screens without a 3D scene are now capped at 60. **Measured (Linux PC)** before the fix: the chapter 2 opening movie took the graphics card from 46 to 93 °C in about 90 seconds; the frame rate is in the table below.
- **A rare crash in heavy scenes is caught** (exit code 23). I saw it in 1 of 12 runs of chapter 2 at FOV 150. The game now recovers instead of closing.
- **Smaller things at level start:** tessellation shaders are built during the warm-up (they cost about 22–25 ms each in the first frame before), and the way the game's memory is mapped on Windows no longer makes Windows fetch a third of the texture data again in the start frame. For the level start as a whole, see the level-start table.

| What you notice | Before | OWL 1.4 | Where, and how many runs |
|---|---|---|---|
| Shaders a list sent from a 4K run dropped | 308–322 | **none** | run count not recorded |
| Movies with the frame limit above 60 or off | 2,000–2,800 FPS at about 300 W | **capped at 60** | Linux PC; after: capped by design, not measured |

## 🧵 The game now makes room when your PC is busy with something else

**What it does.** The game keeps its three busiest graphics threads on a CPU core each, because that is faster. Until now it held on to those cores even while another program was filling them, and the frame rate could drop to half for as long as that lasted. OWL 1.4 notices when one of those cores is full, lets Windows run the threads wherever there is room, and takes the cores back by itself once they are free again.

I found this on my own PC: stretches of 27–37 FPS that lasted 25–110 seconds while other work ran in the background, with nothing wrong in the game itself.

**Measured** on my PC, chapter 2, FOV 150, 1080p, 60 FPS limit. The "other programs" are test programs that keep a CPU busy, not a real encoder or compiler.

| Other programs running | Before (cores always held) | OWL 1.4 | Runs |
|---|---|---|---|
| Nothing | 60 FPS | 60 FPS, cores kept the whole time | 1 after |
| 1 busy program next to one of the three threads | 59.3–60.0 FPS | 59.5–60.0 FPS, cores kept | 1 before, 1 after |
| 4 busy programs on two of the three cores | 23.7–30.5 FPS | 56.5 FPS for the first 5 seconds, then **59.0–60.0 FPS** | 1 before, 1 after |
| 16 busy programs, every core full | 27.5–29.6 FPS, frames up to 130 ms | **50.7–52.1 FPS**, frames up to 29 ms | 1 before, 1 after |

**What it does not do.**
- It does not make the game faster on a PC that is doing nothing else. There it changes nothing: the cores stay with the game from the menu to the end of the level.
- It does not make a busy PC as fast as an idle one. With every core full I still measured 51–52 FPS, not 60.
- It does not touch other programs. Nothing is closed, slowed down or moved, and no Windows setting changes.
- It is not instant. The game needs about half a second to see that a core is full, so the first moments can still cost a few slow frames. After the other work ends it can take up to 30 seconds until the game has its cores back; it checks every 5 to 30 seconds, and a check can cost one slow frame.

**One PC tested.** All of this ran on a Ryzen 7 5800X3D (8 cores, 16 threads) with Windows 11, at one spot of the game, one run per case. **Not tested:** Intel CPUs with P- and E-cores, CPUs with 6 cores or fewer, CPUs without a second thread per core, and real background work like a video encode.

If you want the old behaviour, set the environment variable `GOW3_PIN=hold` (the game keeps its cores whatever happens). `GOW3_PIN=0` turns core pinning off altogether, as before. When the game gives up or takes back its cores, game.log says so in a line that starts with `Threads:`.

## 🖼️ Frame generation, HDR and frame limits

- **HDR output no longer switches off with frame generation.** In 1.3 HDR switched off while frame generation was on. In 1.4 both can be on: it is implemented, and **Not tested** on an HDR screen yet, so I cannot tell you how it looks. It costs about 33 MB of video memory per generated frame at 4K. On the way I fixed a bug that made generated frames about 20 percent brighter than real ones.
- **Frame generation really doubles the frames everywhere** (issues #11 and #31). In scenes like the chapter 1 bedroom most generated frames were lost and the picture looked stair-stepped. **Measured (Linux PC)**: see the tables. **Measured (my PC)** at 1440p with a 60 limit: 2.00, and the time between shown frames varied by 0.34 ms (standard deviation).
- **"Base frame rate"** is a new control next to frame generation: the rate the game itself runs at (Follow the frame rate limit, 30, 35, 40, 45, 50, 60, Unlimited, Match my monitor). A sentence under it tells you what you get, for example "The game runs at 40 FPS, you see 80 (frame generation 2x)".
- **With frame generation on and VSync off, OWL now picks a steadier way to show frames.** See the table below. If you picked a present mode yourself, it is kept.
- **More frame limit choices:** 30, 45, 60, 75, 90, 120, 144, 240, unlimited, and three that follow your monitor: Monitor refresh, Half refresh, and Just under refresh (138 on a 144 Hz screen, 59 on a 60 Hz one).
- **Pacing advice.** When the game cannot hold its limit, the launcher shows one line of advice under the FPS limit. Your saved limit is never changed. A new Display setting, **My screen has variable refresh (G-Sync, FreeSync or VRR)**, picks which advice you get: Auto, Yes or No. On NVIDIA cards OWL asks the driver. On AMD and Intel it cannot ask yet: Auto then shows both kinds of advice, or you set it yourself.
- **The default frame limit and pacing are unchanged in 1.4.** The *My screen has variable refresh* setting and the advice line only change the advice you see. An adaptive frame-limit mode was tried and removed: on my PC (RTX 4090, chapter 2 at 4K, a 120 limit with frame generation) it cost 8–12% of the game's frames (50.9 game FPS against 57.3–58.7) and never paced more evenly than the plain limit.
- **Plainer warnings.** The launcher tells you when your settings make the game run under 40 FPS with frame generation, or when you turn it on for a 60 Hz screen (2x there means a 30 FPS game). Frame generation is still off unless you turn it on.
- **AMD Anti-Lag 2** and **FSR 4.1.2 through AMD's own SDK** are in the build, both off by default. **Not tested** under Windows: no Radeon has run them there. **Measured (Linux PC)**, 2 runs: with Anti-Lag 2 on, the game log shows the driver holding the game before it reads input (16.32 ms per frame at a 60 limit). How much input delay that saves was not measured. FSR 4.1.2 ran there with the Windows build under Proton.

| What you notice | Before | OWL 1.4 | Where, and how many runs |
|---|---|---|---|
| Frames shown per game frame with FSR 3.1 frame generation, Windows build under Proton | 1.45–1.49 | **2.00** | Linux PC, chapter 1 bedroom, 1080p, 60 limit, run count not recorded |
| Frame generation with VSync off: game FPS / stalls in 3 minutes | 30 FPS / 100 stalls (the old choice) | **54 FPS / 10 stalls** | my PC, native 4K, DLSS frame generation, 120 limit, chapter 2, run count not recorded |

## 💻 Memory: 8 GB cards, 16 GB and 32 GB PCs

### The Best texture pack and memory: what was wrong, what changed

**What you could see.** With the Best AI texture pack on, the game's memory use climbed to 28–29 GB at 4K. Windows ran out of room to promise memory and grew the page file by 2–3 GB. On my 32 GB PC the game kept its frame rate and did not stop, but with less memory to spare this is where slowdowns, stutters or a stop with an out-of-memory message come from. 1.3.0 had the same problem.

**The cause.** After a texture of the pack had been uploaded to the graphics card, its data stayed in memory a second time. The line that was meant to give that memory back emptied the buffer but kept its size, so the memory was never handed back.

**What 1.4 changes.** That copy is released right after the upload. The memory that level loads use to stage their uploads is also released sooner: about 1 GB less at the peak.

| What you notice | Before | OWL 1.4 | How it was measured |
|---|---|---|---|
| The game's peak memory, Best pack | 28.4–29.3 GB | **19.8–20.8 GB** | my PC (RTX 4090, 32 GB RAM), prologue, 1080p and 4K Quality, 4 runs before and 4 after, in pairs |
| The lowest free memory left for Windows (free commit) | 0.26–0.49 GB | **6.0–6.9 GB** | the same runs |
| How much the page file grew | 2.1–3.1 GB | **0** | the same runs |
| Frame rate in the level | 58–60 FPS | 58–60 FPS (the same) | the same runs |
| The game's peak memory with the level-load staging change, 1080p / 4K Quality | 19.8 / 20.7 GB | **18.8 / 19.5 GB** | my PC, Best pack, 1 run each |

"Before" is the build just before each fix; its texture pack code was the same as in 1.3.0. Pictures at the same spot of the route showed the same objects and detail (the 4K runs were shown in a 1080p window).

**Limits.** Measured on one PC; other hardware will differ. At 16 GB of RAM the Balanced pack plays but runs tight (**Simulated**, table below); the Best pack was not run at 16 GB and is not promised there. On cards with less video memory the game keeps part of the pack unloaded.

**The launcher warns when Best is chosen with under 24 GB of RAM.** It says so next to the pack choice, in bold red starting with *Warning:* (Best needs about 21 GB of memory at 4K, how much this PC has, and that Balanced is recommended) and asks once more: *Use Best anyway*. If you confirm, Best builds and plays as before; Quick and Balanced are not affected. A bug report and the game's log then say that Best was chosen with that much RAM. Windows and Linux report a little less memory than is installed, so in practice the warning shows when under about 22 GB is reported by Windows or Linux, which means PCs with 16 GB or less; a 24 GB PC gets no warning. *Check my setup* shows the same warning with the same numbers. On Linux, the *Check my setup* line, the line in the game's log and the line in the bug report were checked on the Steam Deck (1 run each): the Deck's 16 GB reads as 15 GB, so it gets the warning.

- **Less stutter on 32 GB PCs with a big shader cache.** A player with an RTX 5090 at 4K and the Best texture pack showed me a PC where OWL kept shaders in memory until only 2.4 GB of RAM was free. The shader preload now leaves a quarter of your RAM free and keeps the shaders you use most; the texture pack loads in smaller steps (64 MB per frame instead of 256) and waits while less than 2.5 GB is free. **Measured (my PC)**, 4K, Best pack, at the title screen: 7.3–8.5 GB of RAM free after the preload. I could not reproduce the player's stutter itself on my PC, so I cannot show that it is gone.
- **8 GB graphics cards at high resolutions** (issue #18). A player's RX 9060 XT 8 GB crashed loading a level at native 4K, while 1440p ran. OWL now gives unused video memory back and tries again before giving up, reserves less on cards under 12 GB, and counts FSR 4's own memory (199 MiB more at 2560x1440, **Measured (my PC)**). The launcher greys out picture sizes that do not fit your card, and if an upscaler fails at a big size, the next start uses a smaller one and tells you in **Check my setup**. **Simulated** only: before the change, an 8 GB budget on my PC held 3.7–3.9 GB for 2.2 GB in use. The game also asks the graphics driver how much video memory is free before it takes more: buffers that no longer fit go to system memory, and a texture that does not fit first makes the game give back idle video memory (`GOW3_VRAM_BUDGET_CHECK=0` turns it off; on my 24 GB card the final build's log said 0 images over the budget). **Not tested** on a real 8 GB card.
- **16 GB RAM PCs:** loading screens no longer spend 2 GiB of scarce RAM on upload buffers. **Not tested** on a 16 GB PC: it is proven by a unit test only.
- **When Windows refuses memory during play, the game no longer crashes.** The texture pack takes only the memory the game leaves free. A refused request first gets a small reserve back while the pack and the texture cache give back what they are not using; if that is still not enough, the game ends with a line that says to lower the render resolution or the texture pack, and the launcher shows that advice. **Simulated** (my PC, with a tool capping the game's memory below what 4K with the Best pack, or 1440p with Balanced, needs, so the game could not run there): before, 4 of 4 starts crashed; with 1.4, 4 of 4 ended with that line. With an earlier version of the change, 1 start in 8 still crashed inside the graphics driver, which the game cannot catch.
- **16 GB of RAM with a texture pack at 4K** (**Simulated**, table below): the Balanced pack plays, runs tight and the page file grows. The Best pack was not run at 16 GB and is not promised there: use a smaller pack at 16 GB. (A page file that cannot grow is an untested risk.)
- **When memory runs out, the message says what ran out.** If your page file is the limit and not your RAM, OWL now says so (issue #5).

| Simulated 16 GB PC, prologue at 4K | The game's peak memory | Lowest free memory left for Windows | Page file grew | Runs |
|---|---|---|---|---|
| No pack, FSR Quality | 11.8 GB | 511 MiB | 2.1 GB | 1 |
| No pack, FSR at full resolution | 12.8 GB | 22 MiB | 4.1 GB | 1 |
| Balanced pack, FSR Quality | 13.9 GB | 59 MiB | 4.1 GB | 1 |

**Simulated**: my PC (32 GB of RAM, a 24 GB card) with a tool leaving only 16 GB of memory free for the game; that is not a real 16 GB PC. In every run the game stayed alive and ran 58–60 FPS in the level, and Windows ran out of free memory and grew the page file.

## 🐧 Linux

OWL now has a **native Linux build**: no Wine, no Proton. **Measured (Linux PC)** means one PC only, and nobody sat in front of it with a mouse: the launcher was driven by a script.

- **Download:** `KillzoneShadowFall-OWL-1.4.0-linux-x86_64.tar.gz`, 111,167,846 bytes, SHA-256 `fc9101263141a898e21e9793a0427022688f845670a67d1d241e2eccc8c8a40d`.
- **Install:** unpack the package and run `install.sh`. It installs to `~/Games/KillzoneShadowFall-OWL` without root. `undo-update.sh` takes one update back, `uninstall.sh` removes it. **There is no automatic update on Linux.**
- **The launcher opens as a page in your browser.**
- **The same as Windows:** the game's menus and the OWL tab in its Options; cheats, free camera, photo mode and third person; field of view, the frame limits and the 60 FPS caps for menus and movies; the shader warm-up; sound; FSR 4 and FSR 3.1 upscaling up to 4K; AMD Anti-Lag 2; Botzone; FSR 3.1 frame generation (2.00 frames shown per game frame, see above); a DualSense on a USB cable.
- **Simulated on Linux:** video memory handling for 8 GB cards, by limiting the 16 GB card.
- **AI texture packs can be built on Linux**, and a pack built on Windows loads too. The pictures are very close to the Windows ones (**Measured** on 36 textures: 45 to 51 dB on average, lowest 37.7 dB; not compared side by side). **Estimated, not measured:** about 7 minutes, 4 hours or 4.5 hours for the three presets on the Linux PC. These times are scaled up from a build of 60 textures; no full Balanced or Best pack has been built on Linux yet.
- **Greyed out on Linux, with the reason:** DLSS, XeSS and FSR 4.1.2. They need Windows files. FSR 4.1.2 does run with the Windows build of OWL under Proton (**Measured (Linux PC)**).
- **Not proven on Linux:** NVIDIA and Intel graphics cards; any system other than Bazzite; HDR (it needs the game started from Steam's Game Mode); a DualSense over Bluetooth; long sessions; anything a person clicks with a mouse.

This stands on Lesca's Linux packaging and on the forks of locossaurorex, TheRhysWyrill, HilistonGit, darokk and deadcoalminer. Thank you.

## 🕹️ Steam Deck

**Which download:** on a Deck, take the Linux package (`KillzoneShadowFall-OWL-1.4.0-linux-x86_64.tar.gz`) and install it in Desktop Mode as its `README-Linux.md` says. It carries the Deck profile; there is no separate Deck download.

**Installed and started on the Steam Deck (Deck LCD, 1 run, with a release-candidate package that had the earlier 1.4 shader list):** a fresh install (*Installed: OWL 1.4.0*, 273 MB), the Deck profile applied by itself (720p with FSR 1, 30 FPS, no FSR 3.1 or frame generation, a 4 GB video memory budget), chapter 1's first scene at 30 FPS, and `uninstall.sh --keep`, which removed the program and kept the `user` folder. **The very first start takes about 3 minutes while shaders are prepared:** 19.7 s to add 11,029 shaders and 16,199 of its 17,593 pipelines to the new cache, 49.8 s to build 16,038 of those pipelines, then the menu. The second start's warm-up took 2.6 s.

**Updated on the Steam Deck with this package (Deck LCD, 2026-12-29, 1 run):** `install.sh` as an update over an earlier 1.4 install, `undo-update.sh` back to it and the update again passed 12 of 12 checks, with the `user` folder unchanged each time; the updated game reached the menu in 8 s. The package before it passed the same 12 checks (1 run).

On a Deck, OWL picks its own profile: 720p scaled to the Deck's screen with FSR 1, a 30 FPS limit, VSync and the frame pacer on. **Measured (Deck LCD)**, on the charger:

| Where | Result | Runs |
|---|---|---|
| Chapter 5 crowd scene, limit off | about 32 FPS (31.8 to 32.7), with the chip at its 15 W limit | 5 |
| The same scene at the 30 limit | held 30 | 3 |
| 15 minutes in that chapter at the 30 limit | held 30, chip at 85 °C, fan at about 5,900 rpm | 1 |
| First scene of chapter 1 | dipped to 22 to 28 FPS for about 35 seconds | 2 |
| The second chapter in the list, limit off | 53 FPS (53.5 and 54.0) | 2 |
| 40 Hz screen setting, heavy scenes | 24 to 32 FPS, never 40 | 2 |
| The PC-style 1080p picture, heaviest view | 22 FPS (22.4 and 22.5) | 2 |
| First scene of chapter 1 after a fresh install of that package, at the 30 limit (2026-12-29) | 30 FPS (mean 29.7, lowest 25.8), 1 shader compile wait of 54 ms, chip at most 74 °C | 1 |
| From pressing Start (Normal) to chapter 1, the same install | 85 s | 1 |
| The opening of chapter 1, 90 s from 15 s after play starts, at the 30 limit, with the 720p patch that ships (2026-12-29, in a gamescope with no screen) | held 30 (a frame every 33.3 ms) | 3 (1 with this package, 2 with the one before it) |

| Choice | The Deck profile | Instead | Runs |
|---|---|---|---|
| FSR 3.1 instead of FSR 1, the heavy view | 32 FPS | **28 FPS** (slower) | 1 |

- Lower graphics settings gain about 1 FPS in the crowd scene. The Deck is at its power limit there.
- **Add to Steam** in the launcher puts the game in your library, with controller layouts for the Deck and button prompts in a Steam style.
- **Not proven on the Deck:** a Deck OLED (never run); the Deck held in the hands (buttons, sound, the launcher in Desktop Mode); battery life (no numbers at all); frame generation; a full playthrough. The install check above ran in a gamescope with no screen: nobody looked at the Deck's own screen or listened, and the game was not started from a Steam tile. Also not tried there: the launcher's folder button, the Deck's own buttons, *Add to Steam* with 1.4.0, an update or `undo-update.sh` over an older install on the Deck, play on battery, and play past the first minute.

## 🎮 Controller

- **DualSense adaptive triggers now really change per weapon.** In 1.3 OWL could not read which weapon you held, so several weapons got the wrong feel (SMGs felt like the rifle). Now SMGs feel like SMGs, the sniper rifles like sniper rifles and the revolver like a pistol, and a grenade no longer turns R2 into the launcher. There is also a new experimental style, per weapon model, off by default. **Not tested**: how it feels, on a real pad.
- **Pads without a touchpad** (Xbox and others): hold **L3** and press the **D-pad** for the four OWL commands that the touchpad swipes give on a DualSense. Tested with a virtual pad only, not yet with a real Xbox pad.
- **Any other pad:** **Set up a controller** in the launcher maps generic and older DirectInput pads.
- **Add to Steam** names the shortcut "Killzone Shadow Fall", so cover-art tools find it, and comes with seven Steam Input layouts (Deck, Steam Controller, Xbox, DualSense, DualShock 4, Switch Pro, generic). The Steam Controller layout was made without the controller.
- **DualSense and Steam:** a note in the launcher now tells you that the DualSense features need Steam Input off for this game.

## 🧰 Launcher

- **A simpler layout.** Five pages: Play, Graphics, Controls, Help & setup, Advanced. The Play page has **Quick settings** (preset, upscaler, frame generation, frame limit, texture pack). Graphics has three tabs: Picture, Display & sound, Performance. No setting changed its meaning, and Classic view is untouched.
- **First setup.** A short wizard: pick the game folder, check it, and run a **60-second test** (or skip it). The test starts a Botzone match by itself and proposes settings for your PC. Nothing is saved until you click **Use these settings**, and there is an undo.
- **Going back is built in.** An update now keeps the version you had. **Advanced > Previous version** takes you back, with your settings from before the update or today's.
- **Safer updates.** A downloaded update must match the SHA-256 its release lists, or nothing is installed.
- **Texture pack presets show how long they take** on cards I measured (RTX 4090: 5 minutes, 3.5 hours or 4 hours). Other cards show no estimate: I will not guess one.
- **Two graphics cards?** Advanced has **Graphics card for the game**.
- **A full list of third-party licences** now ships in the `licenses` folder.

## 🎨 Picture

- **Picture adjustments:** brightness, contrast, saturation and gamma, live while you play; sharpening with RCAS or CAS; a **colour-blind filter** (protanopia, deuteranopia, tritanopia, with a strength slider); and **HUD screen area** from 90 to 100 % for screens that cut off the edges. With everything at its default the picture is exactly as before.
- **Shadow quality** (experimental): standard, high, ultra, max. It costs 14, 54 or 110 MiB more video memory.
- **Softer shadow edges** (experimental, off): for the hard shadow edges in the distance (issue #26). **Not tested**: I have not compared it on screen yet.
- **AI texture packs now cover the textures the game's update changed.**

## 🧪 Intel graphics: test builds, nothing confirmed

Two reports are open: a black picture on a Core Ultra laptop (issue #14) and white dots on an Arc A750 (issue #29). OWL now has an **Intel compatibility mode**, on by itself on Intel cards, and three rounds of test builds were made for the reporters. The third carries two candidate fixes, because I have no Intel card to tell which one is right. **Nothing is confirmed fixed on Intel hardware.** If you have an Arc or a Core Ultra, *Help wanted* is for you.

## 🧯 Fixes, by issue

- **#24, and "Won't launch" on RecompLauncher:** OWL no longer needs Windows symbolic links to combine the game and its update. It works with hard links, long paths, exFAT drives and network shares, and says so in plain words when Windows refuses. **Not tested** on a real exFAT drive.
- **#28, European copy (CUSA00002), "error code 3":** the launcher can now set the language files aside. **Not tested**: I have no European copy. It is built from the reporter's log.
- **#5 and #19, copies that stop at the start:** some copies of the game load a file called `dlcldr.prx`. OWL now answers the call these copies stopped on, and the launcher explains the stop in plain words. **Not tested**: I have no such copy, so I do not know yet whether those two reports are fixed.
- **#22:** the first-turn stutter and the wide field of view, above.
- **#18:** 8 GB cards, above.
- **#11 and #31:** frame generation, above.
- **#14 and #29:** Intel, above. Still open.

## 🔎 For the curious: diagnostics

- **Check my setup** records plain facts about your game files (sizes and checksums, never the files) and tells you when to open an issue.
- **Crash replay:** OWL keeps your controller input of the last 5 sessions on your PC, so a crash can be played back. Nothing leaves your PC.
- **game.log** has new lines: a pacing summary every 30 seconds, `GPU busy:`, your settings at the start, and `Threads:` when the game gives up or takes back its cores.

## ⚠️ What might still go wrong

- **Shader pauses can still happen the first time you meet something new**, mostly in Botzone and multiplayer. **Measured (my PC)** on an empty cache with the texture pack off: 26 shader builds in 19.5 minutes across 10 chapters, and 201 in 21.4 minutes across the 10 base Botzone maps. That was with a slightly smaller list than the one that ships.
- **The start of a level still has a short freeze**, shorter than before: see the level-start table.
- **Rarely, a level start runs short of RAM.** When the graphics driver's own cache has lost part of OWL's shaders, OWL loads them from its own stored copies, and that start needs far more memory: on my 32 GB PC up to 11.7 GB instead of about 3 GB. OWL then leaves some shaders to be built in the game, so that start has more shader waits, and the low-memory warning can show. It happened in 4 of 172 test starts, with older shader lists too; in the two newest of them the game kept running. It is not fixed in 1.4.0, which has one small guard in this path: the shader preload now switches to its stored copies only after two slow groups of 64 shaders in a row, not one (on my PC a single slow group had made it load thousands of stored copies of about 2 MiB each, for no gain in speed). It is unit-tested only and never had a game run, because a driver cache that has lost shaders could not be made to happen on purpose; it does not fix this start.
- **Under heavy background load the game is slower than on an idle PC**: 51–52 FPS instead of 60 with every core full, on my PC.
- **Steam Deck:** 30 FPS is the target, and the first scene of chapter 1 dips under it.
- **Text at 720p on 16:10 screens, the Steam Deck included:** At 720p on a 16:10 screen, which includes the Steam Deck (1280x800), the menu footer and the loading tip can sit high or be cut off (the Select button shifted left). Not seen on 16:9 screens. A Deck-only fix was tried: it costs about 8 FPS at the 30 FPS preset, so it was not shipped; a better fix is planned for 1.5.
- **Intel graphics:** black picture or white dots may remain.
- **The Benchmark page** has no Run button yet. It stays hidden until a full run has passed.

## 🚫 Not tested

Nobody has run these. If you do, tell me how it went.

- **Windows:** any AMD or Intel graphics card, so also AMD Anti-Lag 2 and FSR 4.1.2 under Windows, and the Intel compatibility mode; a real 8 GB or 16 GB graphics card; a PC with 16 GB of RAM; Intel processors with P- and E-cores and processors with 6 cores or fewer, for the new core sharing; a real exFAT drive; Windows 10.
- **Linux:** NVIDIA and Intel graphics cards; any system other than Bazzite; DLSS and XeSS under Proton; HDR; a DualSense over Bluetooth; the launcher clicked by a person.
- **Steam Deck:** a Deck OLED; the Deck held in the hands; battery life or any play on battery; frame generation; a full playthrough; the game on the Deck's own screen or started from a Steam tile; the launcher's folder button; the Deck's own buttons; *Add to Steam* with 1.4.0; play past the first minute.
- **Game copies:** a European copy; a copy that needs `dlcldr.prx`.
- **Controllers:** the per-weapon-model trigger feel; L3 + D-pad swipes on a real pad; the Steam Controller layout on a Steam Controller.
- **Picture:** HDR output together with frame generation, looked at on an HDR screen; Softer shadow edges; Shadow quality compared on screen.
- **The Best warning:** a person clicking *Use Best anyway* on the Steam Deck (there a script wrote the confirm; the click was tried on Windows with an earlier build); a PC with 16 GB of RAM other than the Deck; a real Best pack on the Deck; playing for long with Best on 16 GB of RAM (only the warning and the log lines are proven).
- **What the test of the final Windows zip covered** (my PC with an RTX 4090, 1 run each): a fresh install reached chapter 2 at 4K with FSR 3.1 and FSR 3.1 frame generation 2x (59.1 FPS) and with DLSS and DLSS frame generation 2x (64.8 FPS); an update from 1.3.0 by extracting the zip over the folder (see *Upgrading*); a simulated driver that cannot make some shader pipelines, the failure in #39: the game stayed up in chapter 2 at 66.2 FPS, left out the 487 preload pipelines and 9 drawn ones it refused, and never stopped. That was a simulation on my card only, never on a real RX 9070 XT. The Spanish text of the OWL tab in the game's Options fits its button at 1080p and 4K.
- **Not part of the test of the final Windows zip** (earlier builds ran some of these): the OWL page that tab's button opens, and that text at 720p; FSR 4; XeSS; DLSS 3x and 4x frame generation (it needs an RTX 50); HDR; exclusive fullscreen; the launcher's update button and **Advanced > Previous version** (only extracting the zip over the folder was tested); a campaign save or a texture pack coming through the update (only the settings and the profile save were checked); building a texture pack at all; more than 40 seconds of play in chapter 2 per run; a 1.3.0 cache filled by playing (the test cache came from 1.3.0's own first start); other graphics cards; a PC with 16 GB of RAM (only the warning text was checked, on an earlier build).
- **Balanced texture pack at 4K on a 16 GB card:** not measured on Windows with this build. **Measured** on Linux with an earlier 1.4 build and a 16 GB card (RX 9070 XT, 5 minutes of chapter 1, 1 run each): Balanced held 60 FPS at 4K with FSR 4 Quality with no texture loads put off, and at 4K full size with a 30 FPS limit it put off 32 loads in 5 minutes. The Best pack did not fit there (1,537 loads put off in 5 minutes already at 1080p); it has only run in full on my 24 GB card.

## 🛠️ What I'm working on

Not in this build yet:

- A faster path in the graphics command thread is proven in 60 runs and stays off in 1.4. It is a candidate for 1.5.
- For 1.5: a memory cap (4096 MiB) for the shaders loaded from OWL's stored copies, and finding out why the NVIDIA driver's own cache loses shaders (the cause of the rare RAM-short start).
- For 1.5: text that fits 720p on 16:10 screens (the Steam Deck) without costing frame rate.

## 🙋 Help wanted

- **Intel Arc and Core Ultra** owners: issues #14 and #29 need you.
- **AMD Radeon** owners on Windows: does Anti-Lag 2 work? Does FSR 4.1.2?
- **8 GB and 16 GB graphics cards**, and **PCs with 16 GB of RAM**.
- **Linux** players on anything that is not Bazzite with a Radeon.
- **Steam Deck** players, **OLED** above all: how does it play in your hands, and how long does the battery last?
- **Anyone with the European copy**, or any copy that is not US 01.81 CUSA00190.
- **Shader lists**, from Botzone and multiplayer above all.

**How to help (all clicks, no command line):**
1. Play for a while: a few chapters, with some fighting and cutscenes.
2. **To send a report:** open **Help & setup** and click **Create support file**. Click **See what's sent** first if you want to look inside. Then open a new issue on GitHub (the **"Hardware report"** or **"Bug report"** form), drag in the zip and tell me your graphics card and what happened.
3. **To share your shader list:** on the launcher's main page, find **Help make OWL smoother** and click **Send on GitHub**. It opens the ready-made **"Shader list"** form; drag in the file and submit. Only shader IDs are in it: no personal data, no game files.

## ⬆️ Upgrading and going back

- **Upgrading from 1.3.0 on Windows:** use the launcher's update button, or download the zip below and **extract it over your OWL folder**. Your settings, saves and texture packs (the `user` folder) are kept. **Measured (my PC)**, extracting the final zip over a 1.3.0 folder, 1 run: every 1.3.0 setting was kept (all 81 lines of `settings.ini` and all 53 keys of `launcher.json`), 13 new settings were added, and the profile save was byte for byte the same. The first start after the update was ready 56 s after the launcher started (43 s of it preparing shaders); later starts took about 9 s.
- **The first start after updating from 1.3 prepares shaders for about 40 s, once.**
  - **What you will see:** before the menu, a loading screen titled **Shader preloading**, with a bar and counts.
  - **Why:** 1.4 checks whether your shader cache was ever filled from the list that ships with OWL. A cache that was only filled by playing (for example after a start in low-memory mode) gets the list now, so those shaders no longer have to be built in the middle of a level. Nothing in your cache is removed.
  - **How long:** about 40 s, once: 43 s on my PC with the final zip extracted over a 1.3.0 folder, at 1080p. If you turn an upscaler or frame generation on later, that first start adds their shaders once more (about 5 s). Later starts take about 7–10 s, depending on the chapter (about 9 s after this update; 9.1 s in chapter 5 at 4K). Measured on one PC with a fast SSD, 1 run each; a slower disk or CPU takes longer.
  - **On a Steam Deck** (a fresh install, 1 run): the very first start takes about 3 minutes while shaders are prepared; the second start's warm-up took 2.6 s.
  - **Memory:** this start peaks at about 3 GB of memory; later starts at about 3.0–3.2 GB with the final list (1 run each). One rare kind of start needs much more: see *What might still go wrong*.
  - **It happens once.** Later starts skip it.
  - **If it looks stuck:** wait. It is reading your game files and writing shaders. Closing the game during this step is safe: the next start finishes the job. The one shader being built at that moment is left out and built later, when the game needs it.
  - **To turn it off:** set the environment variable `GOW3_WARMUP_LATE_SEED=0`. The game then starts as before and builds those shaders while you play, which means more short pauses in a level.
- **Want to go back to 1.3.0?** Open **Advanced > Previous version**. OWL can fetch `KillzoneShadowFall-OWL-1.3.0-windows.zip` (180,158,642 bytes) from the 1.3.0 release on GitHub after one click, and checks that it is exactly the published file before it installs anything.
- **On Linux:** run the new package's `install.sh`. The old version is kept as `app.previous`, and `undo-update.sh` takes you back one step.

## ❤️ Thank you

**To everyone who sent a shader list that ships in 1.4:**
@Admiralbison · @MonoPhantom · @akashraj1988 · @alinaji97

**To everyone whose report shaped this release:**
- @duke912: the stutter at FOV 150 (#22), which led to three separate fixes
- @MonoPhantom and @edinwolf: frame generation that still felt like 30 FPS (#11, #31)
- @challengeriver: the 8 GB card crashes (#18)
- @jefsaylo: the game that would not launch from a network share (#24)
- @ppmeis: the European copy (#28)
- @gitsjd and @markusdev: the stops after the shader step (#5, #19)
- @Kindrede-Lab and @ghdfjkgh10: for testing build after build on Intel graphics (#14, #29)
- the RTX 5090 player whose log showed the memory squeeze on 32 GB PCs

**And to the people this stands on:**
- **Lesca**, for the Killzone Shadow Fall PC port that OWL is built on, and for the Linux packaging.
- **locossaurorex**, **TheRhysWyrill**, **HilistonGit**, **darokk** and **deadcoalminer**, whose forks the Linux and Steam Deck work builds on.
- The **shadPS4 team**, for the video core.
- **BlackPope215** and **Arsh Kumar Singh**, for the stream-out work and CPU fixes.
- **Felipe Prado** (SpartanPort), the base of Lesca's port.
- **Supermedo**, **deadinside28**, **Mevlock**, **HayatoG**, **clearfeather**, **pearlxcore** and **Marakesch**, as in the README.
- **NVIDIA** (DLSS and Reflex), **AMD** (FidelityFX FSR 3.1, FSR 4 through FireBurn's Vulkan work, and Anti-Lag 2) and **Intel** (XeSS, whose own DLL ships in the zip under Intel's licence), for their SDKs.
- **Microsoft** (DirectXTex), **Real-ESRGAN** and **ncnn**, for the tools behind the AI texture packs.
- For the DualSense work: **Nielk1**'s TriggerEffectGenerator (MIT), **SDL** (zlib), and **SpartanPort** (GPL).
- **Claude** (Anthropic), through Claude Code, for code, fixes and documentation under my direction.
- **Everyone who tested, commented, shared a log or just said thanks.**

Good hunting. 🦉
— Buser

---

### Third-party files
The zip holds NVIDIA's DLSS files (`nvngx_dlss.dll`, `nvngx_dlssg.dll`) and Intel's XeSS file (`libxess.dll`) in `bin`.
These upscaler libraries are separate third-party files under their own licences; you can delete them.
The licences of all third-party files are in the `licenses` folder, with a list in `licenses\THIRD-PARTY-NOTICES.md`.

### Virus scan
The zip: `KillzoneShadowFall-OWL-1.4.0-windows.zip`, 184,761,178 bytes.
SHA-256 of the zip: `deeec5cd1e9f998bb1f2c8a4a16f5a5836fc752a4ee37272ce94deb8d6448116`
VirusTotal: [the Windows zip, 0 of 58 engines flagged it](https://www.virustotal.com/gui/file/deeec5cd1e9f998bb1f2c8a4a16f5a5836fc752a4ee37272ce94deb8d6448116). Also scanned: [the Linux package, 0 of 57](https://www.virustotal.com/gui/file/fc9101263141a898e21e9793a0427022688f845670a67d1d241e2eccc8c8a40d) and [the Steam Deck archive, 0 of 58](https://www.virustotal.com/gui/file/bd5c2103284c0e26a91b5baecefd4d7c7c5028fd2e5ece875fed291f2c1da518).
