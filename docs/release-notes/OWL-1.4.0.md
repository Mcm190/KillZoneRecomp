> [!IMPORTANT]
> **No game files are included.** You need your own dump of Killzone Shadow Fall: the **US version 01.81 (CUSA00190)** is the one I test with. Other regions are welcome to try, but I can't test them (see *Help wanted*).
>
> OWL is free software under the **GNU GPL v2 or later**, like Lesca's port it is built on. All original credits stay.

## OWL 1.4

**[PLACEHOLDER: one opening line from Jan, in his own words, like the first line of the 1.3 notes]**

Hi, Buser here. 1.3.0 came out on December 22. 1.4 is 346 commits later. The short version: fewer pauses the first time you turn the camera, a game that shares the processor when your PC is busy, HDR that no longer switches off with frame generation, a launcher that is easier to find your way in, and two new places to play: a native Linux build and a Steam Deck profile.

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

## 📊 Before and after, in numbers

"Before" is the build just before each fix, which is not always 1.3.0. "1 run each" means one run before and one after.

| What you notice | Before | OWL 1.4 | Where, and how many runs |
|---|---|---|---|
| First camera turn of a level with DLSS on: worst frame, chapter 2 | 97.1 ms | **25.2 ms** | my PC, 4K DLSS Performance, 1 run each |
| The same in chapter 4 at FOV 150 | 161.7 ms | **18.3 ms** | my PC, 1 run each |
| The same with DLSS frame generation, chapter 2 at FOV 150 | 194.8 ms | **42.5 ms** | my PC, 1 run each |
| Shader pauses in that first turn, chapter 2 | 115 (1,261 ms of waiting) | **49** (162 ms) | my PC, 1 run each |
| First level start on a new shader cache with FSR at 4K: the start frame | 5.3–5.5 s | **336 and 349 ms** | my PC, prologue, 3 runs before, 2 after |
| Heavy forest at FOV 150: frames over 25 ms in 55 seconds | 37 | **4** | my PC, chapter 2, 1080p, run count not recorded |
| The same scene: frame rate at a 60 limit | 58.2 FPS | **59.7 FPS** | the same runs |
| 4 other busy programs on the game's cores | 23.7–30.5 FPS | **59.0–60.0 FPS** (56.5 in the first 5 seconds) | my PC, chapter 2 at FOV 150, 1 run each |
| 16 other busy programs, every core full | 27.5–29.6 FPS, frames up to 130 ms | **50.7–52.1 FPS**, frames up to 29 ms | my PC, 1 run each |
| Frames shown per game frame with FSR 3.1 frame generation, chapter 1 bedroom | 1.25–1.32 | **2.00** | Linux PC, run count not recorded |
| Shaders that ship with OWL | 9,433 variants, 12,156 pipelines | **10,355 variants, 13,939 pipelines** | counted in the shipped list |
| The pause when a level starts: worst frame, chapters 2 and 5 | 209–237 ms and 169–226 ms (1.3.0 notes) | **[PLACEHOLDER: level-start frame of chapters 2 and 5 on the final 1.4 build, 3 runs per arm. So far only one run per number on a development branch: chapter 2 187 ms, chapter 5 96 + 97 ms or 214 ms. No gain is claimed until this is run.]** | my PC |

---

## 🚀 Smoother

- **The first camera turn of a level no longer stutters** (issue #22). (A *shader* is a small program the graphics card has to build before it can draw something new; building it is what causes the little hitch.) With DLSS, FSR or frame generation on, about 250 shaders that write motion information were never prepared in advance, so the game built them the first time you turned the camera: 110–150 pauses in one go. OWL now loads them during the warm-up. See the table. It costs 0.6–1.0 GiB more memory during the warm-up. **Measured (my PC)**, 1 run each.
- **A new shader cache gets those shaders too**, so your very first level start with an upscaler no longer freezes for seconds. **Measured (my PC)**, prologue, 4K with FSR: the start frame went from 5.3–5.5 s (3 runs) to 336 and 349 ms (2 runs). If you turn an upscaler on later, OWL adds what is missing once at the next start: 19.9 s (1 run). The level start right after that one-time step still had 143 shader pauses in its first frame (713 ms, 1 run), because those shaders are new to your cache. After that they are there.
- **More shaders ship with OWL**: 10,355 variants and 13,939 pipelines, up from 9,433 and 12,156. They come from the lists players sent (see *Thank you*) and from my own run through the 10 base Botzone maps. Your cache picks up the new ones by itself at the first start after the update. **[PLACEHOLDER: how long that one-time step takes on a 1.3.0 cache; not measured for 1.4.]**
- **"Share my shader list" now keeps the shaders that upscalers need.** Before, every list sent from a 4K run silently dropped 308–322 of them.
- **Heavy scenes at a wide field of view run more evenly** (issue #22). The game used to stop and wait for the graphics card many times per frame in scenes like the chapter 2 forest. **Measured (my PC)**, 4K DLSS Performance, 60 limit, FOV 150: the time lost in those waits fell from 48–59 ms per second to 3–13 ms, and the worst frame in chapter 5 from 98 ms to 31 ms (run count not recorded). At 1080p in the forest, frames over 25 ms went from 37 to 4 in 55 seconds.
- **Movies no longer run at thousands of frames per second.** With the limit above 60 or off, movies and screens without a 3D scene are now capped at 60. **Measured (Linux PC)** before the fix: a movie ran at 2,000–2,800 FPS at about 300 W, and the chapter 2 opening movie took the graphics card from 46 to 93 °C in about 90 seconds.
- **A rare crash in heavy scenes is caught** (exit code 23). I saw it in 1 of 12 runs of chapter 2 at FOV 150. The game now recovers instead of closing.
- **Smaller things at level start:** tessellation shaders are built during the warm-up (they cost about 22–25 ms each in the first frame before), and the way the game's memory is mapped on Windows no longer makes Windows fetch a third of the texture data again in the start frame. I do not have a clean before-and-after for the level start as a whole yet: see the last row of the table.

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
- **Frame generation really doubles the frames everywhere** (issues #11 and #31). In scenes like the chapter 1 bedroom most generated frames were lost and the picture looked stair-stepped. **Measured (Linux PC)**, FSR 3.1 at 1080p with FSR 3.1 frame generation, 60 limit: 1.25–1.32 frames shown per game frame before, 2.00 after. The Windows build under Proton: 1.45–1.49 before, 2.00 after. **Measured (my PC)** at 1440p with a 60 limit: 2.00, and the time between shown frames varied by 0.34 ms (standard deviation).
- **"Base frame rate"** is a new control next to frame generation: the rate the game itself runs at (Follow the frame rate limit, 30, 35, 40, 45, 50, 60, Unlimited, Match my monitor). A sentence under it tells you what you get, for example "The game runs at 40 FPS, you see 80 (frame generation 2x)".
- **With frame generation on and VSync off, OWL now picks a steadier way to show frames.** **Measured (my PC)**, native 4K, DLSS frame generation, 120 limit, chapter 2: 54 game FPS and 10 stalls in 3 minutes, against 30 game FPS and 100 stalls with the old choice. If you picked a present mode yourself, it is kept.
- **More frame limit choices:** 30, 45, 60, 75, 90, 120, 144, 240, unlimited, and three that follow your monitor: Monitor refresh, Half refresh, and Just under refresh (138 on a 144 Hz screen, 59 on a 60 Hz one).
- **Pacing advice.** When the game cannot hold its limit, the launcher shows one line of advice under the FPS limit. Your saved limit is never changed. A new Display setting, **My screen has variable refresh (G-Sync, FreeSync or VRR)**, picks which advice you get: Auto, Yes or No. On NVIDIA cards OWL asks the driver. On AMD and Intel it cannot ask yet: Auto then shows both kinds of advice, or you set it yourself.
- **Plainer warnings.** The launcher tells you when your settings make the game run under 40 FPS with frame generation, or when you turn it on for a 60 Hz screen (2x there means a 30 FPS game). Frame generation is still off unless you turn it on.
- **AMD Anti-Lag 2** and **FSR 4.1.2 through AMD's own SDK** are in the build, both off by default. **Not tested** under Windows: no Radeon has run them there. **Measured (Linux PC)**, 2 runs: with Anti-Lag 2 on, the game log shows the driver holding the game before it reads input (16.32 ms per frame at a 60 limit). How much input delay that saves was not measured. FSR 4.1.2 ran there with the Windows build under Proton.

## 💻 Memory: 8 GB cards, 16 GB and 32 GB PCs

- **Less stutter on 32 GB PCs with a big shader cache.** A player with an RTX 5090 at 4K and the Best texture pack showed me a PC where OWL kept shaders in memory until only 2.4 GB of RAM was free. The shader preload now leaves a quarter of your RAM free and keeps the shaders you use most; the texture pack loads in smaller steps (64 MB per frame instead of 256) and waits while less than 2.5 GB is free. **Measured (my PC)**, 4K, Best pack, at the title screen: 7.3–8.5 GB of RAM free after the preload. I could not reproduce the player's stutter itself on my PC, so I cannot show that it is gone.
- **8 GB graphics cards at high resolutions** (issue #18). A player's RX 9060 XT 8 GB crashed loading a level at native 4K, while 1440p ran. OWL now gives unused video memory back and tries again before giving up, reserves less on cards under 12 GB, and counts FSR 4's own memory (199 MiB more at 2560x1440, **Measured (my PC)**). The launcher greys out picture sizes that do not fit your card, and if an upscaler fails at a big size, the next start uses a smaller one and tells you in **Check my setup**. **Simulated** only: before the change, an 8 GB budget on my PC held 3.7–3.9 GB for 2.2 GB in use. **Not tested** on a real 8 GB card.
- **16 GB RAM PCs:** loading screens no longer spend 2 GiB of scarce RAM on upload buffers. **Not tested** on a 16 GB PC: it is proven by a unit test only.
- **When memory runs out, the message says what ran out.** If your page file is the limit and not your RAM, OWL now says so (issue #5).

## 🐧 Linux

OWL now has a **native Linux build**: no Wine, no Proton. **Measured (Linux PC)** means one PC only, and nobody sat in front of it with a mouse: the launcher was driven by a script.

- **Install:** unpack the package and run `install.sh`. It installs to `~/Games/KillzoneShadowFall-OWL` without root. `undo-update.sh` takes one update back, `uninstall.sh` removes it. **There is no automatic update on Linux.**
- **The launcher opens as a page in your browser.**
- **The same as Windows:** the game's menus and the OWL tab in its Options; cheats, free camera, photo mode and third person; field of view, the frame limits and the 60 FPS caps for menus and movies; the shader warm-up; sound; FSR 4 and FSR 3.1 upscaling up to 4K; AMD Anti-Lag 2; Botzone; FSR 3.1 frame generation (2.00 frames shown per game frame, see above); a DualSense on a USB cable.
- **Simulated on Linux:** video memory handling for 8 GB cards, by limiting the 16 GB card.
- **AI texture packs can be built on Linux**, and a pack built on Windows loads too. The pictures are very close to the Windows ones (**Measured** on 36 textures: 45 to 51 dB on average, lowest 37.7 dB; not compared side by side). **Measured (Linux PC)**: 7 minutes, 4 hours or 4.5 hours for the three presets.
- **Greyed out on Linux, with the reason:** DLSS, XeSS and FSR 4.1.2. They need Windows files. FSR 4.1.2 does run with the Windows build of OWL under Proton (**Measured (Linux PC)**).
- **Not proven on Linux:** NVIDIA and Intel graphics cards; any system other than Bazzite; HDR (it needs the game started from Steam's Game Mode); a DualSense over Bluetooth; long sessions; anything a person clicks with a mouse.

This stands on Lesca's Linux packaging and on the forks of locossaurorex, TheRhysWyrill, HilistonGit, darokk and deadcoalminer. Thank you.

## 🕹️ Steam Deck

**[PLACEHOLDER: which download Deck players take: the Linux package (it carries the Deck profile) or the separate Deck build. Decision at the freeze.]**

On a Deck, OWL picks its own profile: 720p scaled to the Deck's screen with FSR 1, a 30 FPS limit, VSync and the frame pacer on. **Measured (Deck LCD)**, on the charger:

| Where | Result | Runs |
|---|---|---|
| Chapter 5 crowd scene, limit off | about 32 FPS (31.8 to 32.7), with the chip at its 15 W limit | 5 |
| The same scene at the 30 limit | held 30 | 3 |
| 15 minutes in that chapter at the 30 limit | held 30, chip at 85 °C, fan at about 5,900 rpm | 1 |
| First scene of chapter 1 | dipped to 22 to 28 FPS for about 35 seconds | 2 |
| The second chapter in the list, limit off | 53 FPS | 1 |
| 40 Hz screen setting, heavy scenes | 24 to 32 FPS, never 40 | 2 |
| The PC-style 1080p picture, heaviest view | 22 FPS | not recorded |

- Lower graphics settings gain about 1 FPS in the crowd scene. The Deck is at its power limit there.
- FSR 3.1 instead of FSR 1 cost frames in the one run I made: 28 FPS instead of 32.
- **Add to Steam** in the launcher puts the game in your library, with controller layouts for the Deck and button prompts in a Steam style.
- **Not proven on the Deck:** a Deck OLED (never run); the Deck held in the hands (buttons, sound, the launcher in Desktop Mode); battery life (no numbers at all); frame generation; a full playthrough.

## 🎮 Controller

- **DualSense adaptive triggers now really change per weapon.** In 1.3 OWL could not read which weapon you held, so several weapons got the wrong feel (SMGs felt like the rifle). Now SMGs feel like SMGs, the sniper rifles like sniper rifles and the revolver like a pistol, and a grenade no longer turns R2 into the launcher. There is also a new experimental style, per weapon model, off by default. **Not tested**: how it feels, on a real pad.
- **Pads without a touchpad** (Xbox and others): hold **L3** and press the **D-pad** for the four OWL commands that the touchpad swipes give on a DualSense. **[PLACEHOLDER: one run with a real Xbox pad showing that the swipe picks an OWL command in the game. So far it was tested with a virtual pad only.]**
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
- **The start of a level still has a short freeze.** See the last row of the table: no new number yet.
- **Starts after the first one take longer than the first.** **Measured (my PC)** at 4K: the shader preload took 24–27 s in the session that built the cache and 58–65 s in later sessions (seen in every run of four test blocks). I do not know yet whether 1.3 did the same. The cause is found; the fix is not in this build. **[PLACEHOLDER: result of the fix if it is merged before the freeze.]**
- **Under heavy background load the game is slower than on an idle PC**: 51–52 FPS instead of 60 with every core full, on my PC.
- **Steam Deck:** 30 FPS is the target, and the first scene of chapter 1 dips under it.
- **Intel graphics:** black picture or white dots may remain.
- **The Benchmark page** has no Run button yet. It stays hidden until a full run has passed.

## 🚫 Not tested

Nobody has run these. If you do, tell me how it went.

- **Windows:** any AMD or Intel graphics card, so also AMD Anti-Lag 2 and FSR 4.1.2 under Windows, and the Intel compatibility mode; a real 8 GB or 16 GB graphics card; a PC with 16 GB of RAM; Intel processors with P- and E-cores and processors with 6 cores or fewer, for the new core sharing; a real exFAT drive; Windows 10.
- **Linux:** NVIDIA and Intel graphics cards; any system other than Bazzite; DLSS and XeSS under Proton; HDR; a DualSense over Bluetooth; the launcher clicked by a person.
- **Steam Deck:** a Deck OLED; the Deck held in the hands; battery life; frame generation; a full playthrough.
- **Game copies:** a European copy; a copy that needs `dlcldr.prx`.
- **Controllers:** the per-weapon-model trigger feel; L3 + D-pad swipes on a real pad; the Steam Controller layout on a Steam Controller.
- **Picture:** HDR output together with frame generation, looked at on an HDR screen; Softer shadow edges; Shadow quality compared on screen.
- **Balanced texture pack at 4K on a 16 GB card:** **[PLACEHOLDER: not measured yet.]** The Best pack has only run on my 24 GB card.

## 🛠️ What I'm working on

Each of these is written and not in this build yet. **PENDING**: at the freeze, an item that got merged moves up into the list above.

- **PENDING** Memory on 16 GB PCs with a texture pack: the pack takes only what the game leaves free, and a refused allocation no longer closes the game.
- **PENDING** Video memory: asking the driver how much is free before taking more (issue #18).
- **PENDING** A deeper shader list from longer play sessions, and the lists from issues #30 and #32.
- **PENDING** Shorter starts on a cache that was built earlier (see *What might still go wrong*).
- **PENDING** **[PLACEHOLDER: the pacing default, if it changes for 1.4, with its measurement.]**
- A faster path in the graphics command thread is proven in 60 runs and stays off in 1.4. It is a candidate for 1.5.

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

- **Upgrading from 1.3.0 on Windows:** use the launcher's update button, or download the zip below and **extract it over your OWL folder**. Your settings, saves and texture packs (the `user` folder) are kept.
- **The first start after updating** adds the new shaders to your cache once. **[PLACEHOLDER: how long, on a 1.3.0 cache.]**
- **PENDING** **The first start after updating from 1.3 can be one long start.** This is written but not in the build yet, and the numbers are first measurements, not final. If it is not in the final build, this whole item goes.
  - **What you will see:** the shader step before the menu takes much longer than usual, one time. **[PLACEHOLDER: what the screen shows during this step, word for word, and whether it shows progress; from owl-14-botzone.]**
  - **Why:** 1.4 checks whether your shader cache was ever filled from the list that ships with OWL. A cache that was only filled by playing (for example after a start in low-memory mode) gets the list now, so those shaders no longer have to be built in the middle of a level. Nothing in your cache is removed.
  - **How long:** **[PLACEHOLDER: measured time of this first start on a 1.3 cache; from owl-14-botzone. First measurement, not final: about 55 s for a full fill on my PC.]**
  - **It also frees disk space.** OWL used to store the same large block inside every one of its stored pipeline files. Now it stores that block once, and it converts your old files the first time. **[PLACEHOLDER: measured disk space before and after, and the shader preload time of later starts; from owl-14-botzone. First measurements, not final: 22.5 GB before, 173 MiB after; preload 9 s instead of 58–65 s on my PC.]**
  - **It happens once.** Later starts skip it.
  - **If it looks stuck:** wait. It is reading your game files and writing shaders. **[PLACEHOLDER: what happens if the game is closed in the middle of this step; from owl-14-botzone.]**
  - **To turn it off:** set the environment variable `GOW3_WARMUP_LATE_SEED=0`. The game then starts as before and builds those shaders while you play, which means more short pauses in a level.
- **Want to go back to 1.3.0?** Open **Advanced > Previous version**. OWL can fetch `KillzoneShadowFall-OWL-1.3.0-windows.zip` (180,158,642 bytes) from the 1.3.0 release on GitHub after one click, and checks that it is exactly the published file before it installs anything.
- **On Linux:** run the new package's `install.sh`. The old version is kept as `app.previous`, and `undo-update.sh` takes you back one step.

## ❤️ Thank you

**To everyone who sent a shader list that ships in 1.4:**
@Admiralbison · @MonoPhantom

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
SHA-256 of the zip: **[PLACEHOLDER: SHA-256 of the final Windows zip, in backticks on this line]**
VirusTotal: **[PLACEHOLDER: VirusTotal link of the final zip, printed by packaging/windows/release_check.sh]**

<!--
=====================================================================
SOURCES FOR JAN (hidden; every figure in the visible text, and where it comes from)
Written 2026-12-28 at owl-1.4 d3c7e07. "CL" = CHANGELOG-OWL.md, section "OWL 1.4 (in progress)". Commit hashes are
on owl-1.4. Paths under E:\Games\KZSF-build\owl-tools\research\ unless marked.
Machines: my PC = RTX 4090, Ryzen 7 5800X3D, 32 GB, Windows 11. Linux PC ("BuserMachine") = Bazzite, RX 9070 XT,
Mesa 26.3, 5800X3D, 4K TV. Deck LCD = Jan's, driven over the network.

TO CHECK BEFORE PUBLISHING
- Every @name: they come from ISSUE-CLOSURE-14.md (issue -> reporter) and the list commits; open each issue once and
  confirm the handle. The RTX 5090 player has no handle in my sources.
- Every [PLACEHOLDER] and every PENDING line (search for both words; none may remain in the published text).
- The "Not tested" list against what the final QA actually ran.

TABLE
- First camera turn, 97.1 -> 25.2 ms, 161.7 -> 18.3 ms, 194.8 -> 42.5 ms, 115 waits (1261 ms) -> 49 (162 ms): CL
  "no more compile stutter on the first camera turn" (commit cc7c320); PRELOAD-14.md table, one run per arm (A =
  GOW3_MOTION_PRELOAD=0, B = default, same exe). 4K DLSS Performance windowed, limit 60. The value is the max of
  the first-sweep window.
- New cache with FSR at 4K, 5.3-5.5 s (3 runs): commit 4cd5c3f ("176 compile waits in the first frame of the
  prologue, a frame of 5.3 to 5.5 s on an RTX 4090 at a 4K scene (level-start block b18, three runs)"). 336 and
  349 ms, 0 compile waits in the start frame (2 runs): LEVELSTART-14.md 4.14, block b22, rows v1-4k-new and
  v1-4k-new-b, exe fix28m = 39669e4 (in d3c7e07). A third run of this case in block b20 had 1133 ms once, cause
  not known (same section): not in the visible text, decide whether to mention it.
- Frames over 25 ms 37 -> 4 in 55 s, 58.2 -> 59.7 FPS: CL "submit every 256 draws", commit c72ddd0 (2:2, FOV 150,
  1080p). Run count not in the commit.
- Busy programs rows: B56-RELEASE-TEXT.md (block s7 on 2759a4a and the before runs), one run per case. In the
  pinning table the "Nothing" row has a Before value (60 FPS) but its Runs cell says "1 after": the 60 FPS
  before is the limit the game held in earlier runs, not a run of that block. Reword or drop the Before cell.
- 1.25-1.32 -> 2.00 shown per game frame: commit 038619c, BuserMachine, "FSR 3.1 quality 1080p + FSR 3.1 2x,
  limit 60, 5 s windows"; Proton 1.45-1.49 -> 2.00 same commit.
- Shader list 10,355 / 13,939: counted in warmup/variants.list.gz at d3c7e07; commit d3f74eb. 9,433 / 12,156:
  1.3.0 notes.
- Level start 209-237 ms and 169-226 ms: 1.3.0 notes. Branch numbers 187 ms, 96 + 97 or 214 ms: SMOOTHNESS-BAR.md
  row "Level start" (claude/14-levelstart b2c69b6, 12-27, one run per number, "3-run A/B per arm still owed").

SMOOTHER
- "about 250", "110-150 pauses", 0.6-1.0 GiB: CL first-camera-turn entry.
- Top-up 19.9 s; 143 waits (713 ms): LEVELSTART-14.md 4.14 row v1-4k-later (1 run). The 69.9 s of the first
  version (block b21) is in the changelog entry, not in the visible notes.
- 308-322 dropped per export: commit fbde7df.
- 48-59 -> 3-13 ms per second; 98 -> 31 ms at 5:0: CL stream-out entry, commit ebf68da ("4090 + 5800X3D,
  reporter's settings (4K DLSS Performance, limit 60, 45 s camera sweep)"). Run count not in the commit.
- Movies 2,000-2,800 FPS at ~300 W, 46 to 93 C in about 90 s: commit fea5727, on BuserMachine (Linux PC).
- Exit code 23, 1 of 12 runs: commit ad65c13 (merge 92c2a54).
- Tessellation 22-25 ms each: commit ef7939f. "A third of the texture pages": SMOOTHNESS-BAR.md row "Level start"
  and commit 26e176f (533 MB of 1685 MB outside the working set).
- Pinning block: pasted from B56-RELEASE-TEXT.md, "For the release notes".

FRAME GENERATION, HDR, LIMITS
- 33 MB per generated frame at 4K; 20 percent brighter: CL "HDR output together with frame generation", commits
  bc3c4dd, 11ca6e2.
- 2.00 and 0.34 ms at 60 lock 1440p on the 4090: SMOOTHNESS-BAR.md row "Frame-generation spacing" ("60 lock
  1440p: 0.34 ms, 2.00 (display-pass fix 038619c, merged)"). The 0.34 ms is the standard deviation of the shown
  frame spacing; the visible text says "0.34 ms apart in spread": reword if unclear.
- Base frame rate choices and the example sentence: commits e21f4ad, 142a814.
- 54 game FPS / 10 stalls in 3 min vs 30 / 100: commit a40b047 (RTX 4090, native 4K, DLSS FG, limit 120, 2:2,
  Fifo vs Immediate).
- Frame limits, 138 / 59: CL "more frame limit choices" (0ae1164, 658d1c4).
- Pacing advice, VRR setting: commits 90b3ccb, 15b385e, 4bb22f1, fab11fa, 6b10e39. AMD/Intel not asked: 6b10e39.
- Under 40 FPS warning, 60 Hz: commit e1ab031.
- Anti-Lag 2, FSR 4.1.2 untested under Windows: CL entries (88cc107, 7eef2f5, a054da3). Anti-Lag 2 on the Linux PC:
  owl-tools\linux\PARITY-MATRIX.md, "2026-12-26 afternoon" (runs al-nofg-20261226-135319: "the driver held the
  game 16.32 ms per frame before input (worst 16.46), 300 present markers"; al-fg-20261226-140112 with FSR 3.1
  frame generation: 30.59 ms, 151 present markers). No input delay measurement exists.
- HDR with frame generation: implemented (bc3c4dd, 11ca6e2); no record of a look on an HDR screen. The
  coordinator has asked for that check (2026-12-28).
- Linux texture pack closeness: owl-tools\linux\AI-TEXTURES-LINUX-PLAN.md, "Pixel check against the Windows
  pack's copies of the same 36 textures": 12 data textures byte-identical; 24 colour textures, per-channel mean
  45.2 to 51.2 dB, lowest 37.7 dB (one BC1 texture, one channel); "Nobody looked at these 24 side by side."

MEMORY
- 2.4 GB free on the player's PC; quarter of RAM; 64 MB per frame (was 256); 2.5 GB: CL "less stutter on 32 GB
  PCs" (1855590, 33cc2f7). 7.3-8.5 GB free after preload, and "pack residency and gameplay hitches were NOT
  reproduced": docs/RAM2.md.
- RX 9060 XT 8 GB at 4K: commit 05b3d61 and docs/TESTED-ON.md. +199 MiB at 2560x1440: commit 94ab30e. 3.7-3.9 GB
  held for 2.2 GB (emulated 8 GB): commit 16d97f8. Upscaler fallback: cc0cff1, ab8954d.
- 2 GiB at loading screens: commit b9bfe1d, docs/RAM2.md ("proven by unit test only").
- Page file: CL "small page file named" (fed57c5, 8f051c1).

LINUX AND DECK
- Everything, and the "same as Windows" list word for word: launcher/kzsf_linux_notes.py (the On Linux card);
  packaging/linux/kzsf-folder/README-Linux.md, packaging/deck/README-Deck.md, launcher/
  kzsf_linux_notes.py, and the commits listed in E:\Games\KZSF-build\vtmp-release\facts-linux-deck.md.
- Texture pack build times 7 min / 4 h / 4.5 h (Linux), 5 min / 3.5 h / 4 h (RTX 4090): commit 4115637
  ("60-texture runs scaled to the whole pack").
- Deck table: README-Deck.md (2026-12-27 and 12-28). 22 FPS at 1080p: commit 51ff384. FSR 3.1 28 instead of 32:
  README-Deck.md, one run. "On the charger": commit 039ddaa.
- First-visit shader freeze on Linux: fixed by commit 8248da0 and measured by the Linux session (shared note
  linux-native-14-handover.md, 2026-12-27 14:15: chapter 5 first visit, 3 runs per arm, 3432-3471 ms of slow start
  frames before, 203-245 ms after; 2026-12-28: with frame generation on, 107 compile waits, 0.82 s, 2 runs).
  README-Linux.md says so since the release-prep2 branch. These numbers are NOT in the visible notes: add them
  to the Linux section if wanted.
- OPEN: commits 039ddaa / 7414582 report 12-28 runs "on Jan's Deck LCD"; the READMEs say "nobody held it".

CONTROLLER, LAUNCHER, PICTURE
- Weapon '?' in 1.3: commit 6dddc48. Per weapon model: CL (c5ce7b0), "not tuned on a pad".
- L3 + D-pad: commits 3dff103 .. b5bae92; tested with a virtual pad (GOW3_TEST_PAD=xbox360).
- Seven templates, Steam Controller "Made without the controller": commit 6ea078d.
- Layout: 8c0b976. First setup / 60-second test: d04aad2, fab3b30, c750e04, 6ebf217. Previous version: e8a3cb4.
  SHA-256 check: c3f6f4b, 9b45b5b. 1.3.0 zip 180,158,642 bytes: launcher/kzsf_keep.py KNOWN.
- Picture adjustments: 094e61d. Shadow quality +14 / +54 / +110 MiB: 8307bd1. Soft shadows: CL (ff071d4).
- Texture pack update lumps: 158d9e7, 3f334ab.

UPGRADING: THE PENDING FIRST-START ITEM (added 2026-12-28 on the coordinator's request)
- Not merged at d3c7e07. Late seed: commits 2e82ba0 and c307643 (switch GOW3_WARMUP_LATE_SEED=0). Stored
  pipeline binaries: commit 7925926 (
  "11180 files and 22.5 GB", "a pipeline preload of 58-65 s where the session that compiles takes 25 s", "Not
  measured in the game yet"). The figures inside the placeholders (about 55 s, 22.5 GB -> 173 MiB, 9 s) are the
  coordinator's first numbers from its message of 2026-12-28; owl-14-botzone is asked for the measured ones.
- "more short pauses in a level" without the late seed: commit c307643 (chapter 5 built 301 pipelines in the
  level, worst wait 101 ms against 24).

WHAT MIGHT STILL GO WRONG
- 26 builds in 19.5 min (10 chapters), 201 in 21.4 min (10 Botzone maps): docs/shader-coverage.md, RTX 4090, test
  copy, texture pack off, emptied cache, list of 10,076 / 13,168 (before the last list merge).
- Preload 24-27 s vs 58-65 s: LEVELSTART-14.md 4.14 (blocks b19 to b22, 4K).
- 51-52 FPS with every core full: B56-RELEASE-TEXT.md.
=====================================================================
-->
