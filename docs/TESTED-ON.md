# Tested on: what has really been tried

Every row says how we know:

- **Tested**: run on our own PC.
- **Simulated**: our PC made to act like a smaller one, for example a big graphics card held to less video
  memory. A simulation is a hint, not a promise.
- **Not tested**: we have not run it. Where a player told us about their PC in a GitHub issue, the row says
  what they reported. That is their result, not a test of ours.

Only one PC has really been tested: a GeForce RTX 4090 with a Ryzen 7 5800X3D. If your PC is not in the
table, it may still work. Please tell us how it goes, good or bad, in a GitHub issue. Add your
`game.log` (launcher **Logs** button) and the **Check my setup** results.

## PCs

| Graphics card (video memory) | Driver | Processor | RAM | Windows | OWL | Result | How we know |
|---|---|---|---|---|---|---|---|
| GeForce RTX 4090 (24 GB) | NVIDIA 621.24 | Ryzen 7 5800X3D | 32 GB | Windows 11 | 1.2 to 1.3, and 1.4 in development | Plays. True 4K (DLAA) with the Best texture pack: about 77-93 FPS in chapter 2. DLSS frame generation 2x: about 1.98 frames on screen per game frame (1.3). | **Tested** |
| GeForce RTX 4090 held to 8 GB | same | same | same | same | 1.2.1 to 1.3 | 1080p at 60 FPS in our test, without running out of video memory. | **Simulated** |
| GeForce RTX 4090 held to 4 GB | same | same | same | same | 1.3 | The first ~100 s of chapter 2 at 60 FPS at 1080p and at 720p. Other chapters and The Divide not tried. Experimental. | **Simulated** |
| GeForce GTX 980M (4 GB), faked in the launcher only | - | - | - | - | 1.3 | Only the launcher's options were checked (what is greyed out, what Auto picks); the game was not run. | **Simulated** (launcher only) |
| GeForce GTX 1070 (8 GB) | not given | not given | not given | not given | 1.0.3 to 1.2.0 | Black screen, then closed (issue #5): Windows could not reserve the game's memory (error 1450). The logs never reached gameplay. OWL 1.3's memory work answers it; not confirmed yet. | **Not tested** (player report) |
| GeForce GTX 980M (4 GB) | not given | not given | not given | not given | 1.2.x | A few seconds of play, then "out of video memory" (issue #9, in The Divide). 1.3 has a low video memory mode, simulated only. | **Not tested** (player report) |
| Radeon RX 9060 XT (8 GB) | "latest" | not given | not given | not given | 1.2 | Closed with "out of video memory" (issue #18). OWL 1.3 has an 8 GB fix that was only simulated; not confirmed on this card yet. | **Not tested** (player report) |
| Intel Arc graphics, Core Ultra 9 185H | Intel 101.8735 | Core Ultra 9 185H | not given | not given | 1.3.0 | Black screen with a white wedge (issue #14), also with Turn off overlays on. Still open. | **Not tested** (player report) |
| GeForce RTX 5080 | NVIDIA 621.40 | not given | not given | not given | 1.2.0 | Played (sent a shader list, issue #10). Frame generation showed no extra frames (issue #11): fixed in 1.3 (HDR output turned off while frame generation was on; since 1.4 the two can be on together). 3x/4x never tried. | **Not tested** (player report) |
| GeForce RTX 5090 | not given | not given | not given | not given | 1.2.0 | Played (sent a shader list, issue #16). | **Not tested** (player report) |
| GeForce RTX 5090 | not given | Ryzen 9 7950X3D | not given | not given | 1.2.0 | "Error 3 at launch" through RecompLauncher; 1.2.1 added a log line to find the cause. | **Not tested** (player report) |
| GeForce RTX 4090 (another PC) | not given | not given | not given | not given | 1.2.0 | Played (sent a shader list, issue #7). | **Not tested** (player report) |
| Radeon RX 7800 XT | not given | not given | not given | not given | 1.2.0 | Played (sent a shader list, issue #12). | **Not tested** (player report) |
| Radeon RX 9000 series (RDNA 4) | not given | not given | not given | not given | 1.2.0 | Played (sent a shader list, issue #15). | **Not tested** (player report) |
| Radeon 780M (integrated) | not given | Ryzen 7 8840U | not given | not given | 1.3.0 | Played multiplayer maps through RecompLauncher; its log shows waits for new shaders. | **Not tested** (player report) |

A shader list is only written after real play, so "sent a shader list" means the game ran on that PC.
It says nothing about how well it ran.

## Game copies (regions)

OWL needs version **01.81** of the game.

| Title ID | Region | Status | How we know |
|---|---|---|---|
| CUSA00190 | US | Plays (the copy on our test PC). | **Tested** |
| CUSA00002 | Europe | Accepted by the launcher. Players report that it may close at the campaign start (known issue in 1.3). | **Not tested** (player reports) |
| CUSA00065 | Hong Kong / Asia | Accepted by the launcher since 1.2. | **Not tested** |
| CUSA00008 | North America | Accepted by the launcher. | **Not tested** |
| CUSA00191 | Latin America | Accepted by the launcher. | **Not tested** |
| CUSA00085 | Japan | Accepted by the launcher. | **Not tested** |
| Any region, a version other than 01.81 | - | Not supported. A shader list from version 01.00 could not be used either. | **Not tested** |

## Not tried at all

- Windows 10
- PCs with 8 GB or 16 GB of RAM (our PC has 32 GB)
- Real 4 GB and 6 GB graphics cards
- Frame generation 3x and 4x (needs an RTX 50 card)
- HDR output together with frame generation, looked at on an HDR screen (since 1.4 the two can be on together;
  there is no record of a check on an HDR display)
- AMD and Intel graphics cards on our side

Processors other than the Ryzen 7 5800X3D are estimates in the README's "What you need" table, not tests.

## Where these rows come from

- The RTX 4090 runs, the simulated 8 GB and 4 GB runs, and the faked 980M: OWL's own test notes for 1.2, 1.2.1
  and 1.3, and the README.
- The player rows: GitHub issues #5, #7, #9, #10, #11, #12, #14, #15, #16 and #18, and two RecompLauncher
  reports. Each row only gives what the player told us; "not given" means they did not say.
- The regions: the launcher's list of accepted game copies and the 1.3 known issues.

When a new report comes in, add a row with the label it deserves: **Tested** only for a run on our own PC.
