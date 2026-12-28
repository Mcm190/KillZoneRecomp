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
# FSR 3.1 or frame generation; why is in deck-profile.ini). Once.
# A Steam Deck: a Valve board named Jupiter (the Deck LCD: read on one on 2026-12-27) or Galileo (the Deck OLED: from
# the Linux kernel's own list, not seen here). Any other Valve machine is a PC like the rest.
# KZSF_DECK_PROFILE=0: never a Deck. KZSF_DECK_PROFILE=1: a Deck whatever the board says.
# The launcher asks the same way (steam_deck in launcher/kzsf_platform.py); tests/test_deck_detect.py runs both.
is_steam_deck() {
    local dmi=${1:-/sys/devices/virtual/dmi/id} vendor='' product='' board=''
    case ${KZSF_DECK_PROFILE:-} in
        0) return 1 ;;
        1) return 0 ;;
    esac
    { IFS= read -r vendor < "$dmi/board_vendor"; } 2>/dev/null || true
    { IFS= read -r product < "$dmi/product_name"; } 2>/dev/null || true
    { IFS= read -r board < "$dmi/board_name"; } 2>/dev/null || true
    [[ $vendor == Valve* ]] || return 1
    [[ $product == Jupiter || $product == Galileo || $board == Jupiter || $board == Galileo ]]
}
if is_steam_deck; then
    python3 "$here/apply-profile.py" "${KZSF_USER_DIR:-$here/user}" || true
fi
exec python3 launcher/kzsf_launcher.py "$@"
