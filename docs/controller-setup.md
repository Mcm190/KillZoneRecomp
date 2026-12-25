# Controllers SDL does not know (generic, DirectInput, adapters)

Most pads work by themselves. A generic or DirectInput pad, or one behind a console-pad adapter, may be seen by Windows
and still do nothing in the game, because SDL (the library OWL reads pads with) has no button map for it.

* The game says so in `game.log`: `Runtime: pad not recognised: name=... vid=... pid=... guid=...`.
* In the launcher: **Controller > Set up a controller**. Plug the pad in, pick it if the list shows more than one, and press
  what each step asks for (the four right-hand buttons, bumpers, triggers, back/start, stick clicks, the D-pad, both
  sticks). Any step can be skipped; the four right-hand buttons and the left stick are the minimum. *Save* writes the map
  to `user\pad-mappings.txt`; the game reads it at its next start (SDL_GAMECONTROLLERCONFIG_FILE) and treats the pad
  as a normal gamepad (it does not have a touchpad, so the OWL swipe chord applies).
* The learning is done by the game program itself (`KillzoneShadowFall.exe --gamepad-learn`, JSON lines on its output) so
  the button and axis numbers are SDL's own.
* To undo: delete the pad's line from `user\pad-mappings.txt` (or the file).
