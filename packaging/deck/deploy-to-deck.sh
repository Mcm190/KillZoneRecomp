#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds the Steam Deck package and installs it on a Deck over ssh (Desktop or Game Mode, the Deck switched
# on and reachable). Run on the Linux build machine, from the repository, inside an Ubuntu 24.04 build box
# for the build and outside it for the copy (or anywhere with ssh/rsync):
#
#   bash packaging/deck/deploy-to-deck.sh [host=steamdeck] [dir=~/Games/KillzoneShadowFall-OWL]
#     DECK_SKIP_BUILD=1   use the newest dist/KillzoneShadowFall-Deck-*.tar.gz as it is
#     DECK_GAME=<folder>  also copy a game dump (the folder with eboot.bin; ~66 GB with the DLC folders):
#                         rsync, resumable, nothing deleted on the Deck
#
# What it does on the Deck: unpacks the package into <dir> (the player's user/ folder there is kept),
# applies the Deck profile once (apply-profile.py; --force is never used), and prints the Steam shortcut
# steps. It changes nothing outside <dir> and installs nothing system-wide.
set -euo pipefail
host=${1:-steamdeck}
dir=${2:-'~/Games/KillzoneShadowFall-OWL'}
cd -- "$(dirname -- "$0")/../.."
if [[ ${DECK_SKIP_BUILD:-0} != 1 ]]; then
    GOW3_CPU=deck bash build.sh            # Zen 2 (-march=znver2): the Deck's CPU
    bash packaging/deck/build.sh
fi
package=$(ls -t dist/KillzoneShadowFall-Deck-*.tar.gz | head -1)
name=$(basename "$package" .tar.gz)
echo "Package: $package"
ssh -o ConnectTimeout=10 "$host" 'uname -a; df -h ~ | tail -1; (cd /sys/devices/virtual/dmi/id && grep -H . board_vendor sys_vendor product_name board_name 2>/dev/null) || true'
ssh "$host" "mkdir -p $dir"
rsync -a --info=progress2 "$package" "$host:$dir/"
# The package's own files are replaced; user/ (settings, saves, logs, cache) stays.
ssh "$host" "set -e; cd $dir; tar -xzf $name.tar.gz; cp -a $name/. .; rm -rf $name $name.tar.gz
    python3 apply-profile.py \"\${KZSF_USER_DIR:-\$PWD/user}\"; ls"
if [[ -n ${DECK_GAME:-} ]]; then
    [[ -f $DECK_GAME/eboot.bin ]] || { echo "No eboot.bin in $DECK_GAME" >&2; exit 1; }
    ssh "$host" "mkdir -p $dir/game"
    rsync -a --partial --info=progress2 "$DECK_GAME/" "$host:$dir/game/"
    echo "Game copied to $dir/game: choose it in the launcher (./kzsf.sh) once, or set game_dir in user/launcher.json."
fi
cat <<EOF

Installed in $host:$dir. On the Deck:
  1. Desktop Mode: run $dir/kzsf.sh once, choose the game folder (eboot.bin) and press PLAY.
  2. Steam > Games > Add a Non-Steam Game > kzsf.sh; Properties > Launch options: --play
     (no Proton: it is a native Linux program).
  3. Game Mode: Controller layout "Gamepad" (README-Deck.md: Steam Input); Performance: 30 FPS limit off in
     Steam (the game limits itself), or 40 Hz + fps_limit=-1 for 40 FPS.
EOF
