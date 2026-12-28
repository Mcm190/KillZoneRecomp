#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Killzone Shadow Fall OWL for Linux.
#   kzsf.sh           the launcher. Its page opens in your web browser, so it needs a desktop session
#                     (Desktop Mode on a Steam Deck or a Bazzite console).
#   kzsf.sh --play    the game with the saved settings and no launcher: the command Steam runs, also in
#                     Game Mode.
#   kzsf.sh --game=<folder>   sets the game folder without the folder picker.
# Your settings, saves, shader cache and logs live in the user/ folder beside this app/ folder; installing an
# update never touches it. KZSF_USER_DIR=<folder> moves it.
set -euo pipefail
here=$(dirname -- "$(readlink -f -- "$0")")
launcher="$here/Killzone Shadow Fall"
[[ -x $launcher ]] || { echo "The launcher is missing from this folder: $launcher" >&2; exit 1; }
export KZSF_USER_DIR=${KZSF_USER_DIR:-$(dirname -- "$here")/user}
mkdir -p -- "$KZSF_USER_DIR"
# The game window carries the name of the menu entry install.sh writes, so the desktop shows its icon.
export SDL_APP_ID=${SDL_APP_ID:-killzone-shadowfall-owl}
cd -- "$here"
# Started from the menu or from Steam there is no terminal: what the launcher says goes to user/launcher.log
# (the support file takes it), kept under 1 MB.
if [[ ! -t 1 ]]; then
    log=$KZSF_USER_DIR/launcher.log
    if [[ -f $log && $(stat -c %s -- "$log" 2>/dev/null || echo 0) -gt 1048576 ]]; then
        tail -c 262144 -- "$log" > "$log.tmp" && mv -f -- "$log.tmp" "$log"
    fi
    exec >> "$log" 2>&1
    echo "== $(date '+%F %T') kzsf.sh $*"
fi
# First start on a Steam Deck: the Deck profile (deck-profile.ini / deck-launcher.json: 720p with FSR 1, 30 FPS, no
# FSR 3.1 and no frame generation; why is in deck-profile.ini). Once.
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
if [[ ! -e $KZSF_USER_DIR/deck-profile.applied ]] && is_steam_deck; then
    "$launcher" --script "$here/apply-profile.py" "$KZSF_USER_DIR" || true
fi
exec "$launcher" "$@"
