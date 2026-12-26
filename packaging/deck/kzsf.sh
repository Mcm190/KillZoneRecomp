#!/usr/bin/env bash
# Killzone Shadow Fall, native Linux / Steam Deck build.
#   ./kzsf.sh          the launcher (Desktop Mode): choose your dump's folder once, change settings.
#   ./kzsf.sh --play   the game with the saved settings and no launcher window: the command to
#                      add to Steam for Game Mode.
# Settings, saves and logs live in user/ next to this script (KZSF_USER_DIR moves them).
set -euo pipefail
here=$(dirname -- "$(readlink -f -- "$0")")
cd -- "$here"
command -v python3 >/dev/null || { echo 'python3 is needed (SteamOS includes it).' >&2; exit 1; }
# First start on a Steam Deck: the Deck profile (deck-profile.ini / deck-launcher.json: 720p + FSR 1, 30 FPS, no
# FSR 3.1 or frame generation, the RDNA 2 device-loss path). Once; KZSF_DECK_PROFILE=0 skips it.
if [[ ${KZSF_DECK_PROFILE:-1} != 0 && $(cat /sys/devices/virtual/dmi/id/board_vendor 2>/dev/null) == Valve* ]]; then
    python3 "$here/apply-profile.py" "${KZSF_USER_DIR:-$here/user}" || true
fi
exec python3 launcher/kzsf_launcher.py "$@"
