# Crash replay (recording the controller input)

OWL can keep a small recording of what you pressed in each session, so a helper can replay your route and reach the
same crash. It is on by default, **stays on your PC**, and holds only numbers: the time, the PlayStation buttons, the
four stick values and the two triggers. Nothing else is read: no names, folders, accounts, screenshots or keys.

* **Where:** `user\logs\<start time>\pad-input.txt`, next to that session's `game.log`. The last 5 sessions keep theirs.
  Turn it off in the launcher: Controller > *Record my buttons and sticks*.
* **Size:** a drift of a stick or trigger under 3 steps (of 255) is not written, and a file stops at 900 KB, so a long
  session stays small.
* **Sharing:** never automatic. In *Create support file* the dialog has a button, *Add my last controller recording*,
  that puts the newest recording in the zip (and "See what's sent" shows it first). It is not in unless you add it.
* **Replaying (for the helper):** start the game with `GOW3_PAD_REPLAY=<pad-input.txt>` and a pad file
  (`GOW3_PAD_FILE`) that holds the word `replay` at the point where the route starts (the same chapter or checkpoint
  the player started from). The recording plays back from that moment; the player's real input is replaced.
* **Format:** `ms buttons lx ly rx ry l2 r2`, one line per change; lines starting with `#` are comments. Hand-made
  recordings (F9 with `GOW3_PAD_RECORD=<file>`) use the same lines.
