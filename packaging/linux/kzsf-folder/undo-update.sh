#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Puts back the program the last update replaced (app.previous/). Your settings, saves, shader cache and logs
# are not touched. Running it a second time goes forward again: the two versions swap places.
# Double-click it (choose "Execute" / "Run"), or in a terminal:  bash undo-update.sh
set -euo pipefail
here=$(dirname -- "$(readlink -f -- "$0")")
title='Killzone Shadow Fall OWL'

tell() {
    printf '%s\n' "$1"
    [[ -t 1 || -n ${OWL_NO_DIALOGS:-} || -z ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]] && return 0
    if command -v kdialog >/dev/null; then kdialog --title "$title" --msgbox "$1" 2>/dev/null || true
    elif command -v zenity >/dev/null; then zenity --info --no-markup --title "$title" --text "$1" 2>/dev/null || true
    fi
}
fail() { tell "$1"; exit 1; }
field() { sed -n "s/^$1: *//p" "$2" 2>/dev/null | head -1; }

[[ -x $here/app/kzsf.sh ]] || fail "undo-update.sh works in the installed folder (the one that holds app/ and user/)."
[[ -x $here/app.previous/kzsf.sh ]] || fail "There is no earlier version here to go back to (no update has been installed yet). Nothing was changed."
for exe in /proc/[0-9]*/exe; do
    case $(readlink -- "$exe" 2>/dev/null) in "$here/app/"*|"$here/app.previous/"*)
        fail "Killzone Shadow Fall OWL is running. Close the game and the launcher's browser tab, wait a few seconds, then start undo-update.sh again. Nothing was changed.";;
    esac
done
now=$(field package "$here/app/VERSION.txt"); back=$(field package "$here/app.previous/VERSION.txt")
rm -rf -- "$here/app.swap"
mv -- "$here/app" "$here/app.swap"
mv -- "$here/app.previous" "$here/app"
mv -- "$here/app.swap" "$here/app.previous"
[[ -f $here/app/VERSION.txt ]] && cp -f -- "$here/app/VERSION.txt" "$here/VERSION.txt"
tell "You are back on OWL ${back:-the earlier version} (it was ${now:-the newer one}).

Your settings, saves and logs were not touched. The game may prepare its shaders again at the next start.
The menu entry, the Desktop icon and the Steam tile keep working: they point at the same folder.
To go forward again, start undo-update.sh once more."
