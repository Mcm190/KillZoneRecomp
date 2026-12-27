#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Removes Killzone Shadow Fall OWL: the program (app/, app.previous/), the menu entry, the Desktop icon and the
# OWL controller templates it put into Steam. Your user/ folder (settings, saves, shader cache, logs, texture
# packs) is KEPT unless you say otherwise:
#   bash uninstall.sh          asks whether to delete user/ too (a double-click asks in a window)
#   bash uninstall.sh --keep   keeps user/ without asking
#   bash uninstall.sh --all    deletes user/ too, without asking
# The tile in Steam is yours to remove: right-click it > Manage > Remove non-Steam game from your library.
set -euo pipefail
main() {
    local here title answer='' exe folder entry removed='' kept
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

    [[ -x $here/app/kzsf.sh || -x $here/app.previous/kzsf.sh || -f $here/.owl-installed-files ]] ||
        fail "uninstall.sh works in the installed folder (the one that holds app/ and user/). Nothing was removed."
    for exe in /proc/[0-9]*/exe; do
        case $(readlink -- "$exe" 2>/dev/null) in "$here/app/"*|"$here/app.previous/"*)
            fail "Killzone Shadow Fall OWL is running. Close the game and the launcher's browser tab, wait a few seconds, then start uninstall.sh again. Nothing was removed.";;
        esac
    done

    case ${1:-} in
        --all) answer=all;;
        --keep) answer=keep;;
        '') if [[ ! -d $here/user ]]; then answer=keep
            elif [[ -t 0 && -t 1 ]]; then
                read -r -p "Also delete your settings, saves, shader cache and logs ($here/user)? Type yes to delete them, anything else keeps them: " kept
                [[ $kept == yes ]] && answer=all || answer=keep
            elif [[ -z ${OWL_NO_DIALOGS:-} && -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]] && command -v kdialog >/dev/null; then
                kdialog --title "$title" --warningyesno "Remove Killzone Shadow Fall OWL from this PC.

Also delete your settings, saves, shader cache and logs?
($here/user)

Yes deletes them for good. No keeps them." 2>/dev/null && answer=all || answer=keep
            elif [[ -z ${OWL_NO_DIALOGS:-} && -n ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]] && command -v zenity >/dev/null; then
                zenity --question --no-markup --default-cancel --title "$title" --text "Remove Killzone Shadow Fall OWL from this PC.

Also delete your settings, saves, shader cache and logs?
($here/user)

Yes deletes them for good. No keeps them." 2>/dev/null && answer=all || answer=keep
            else answer=keep
            fi;;
        *) fail "Unknown option $1. Use --keep or --all, or no option to be asked.";;
    esac

    # Only OWL's own things, each by name: the program folders, the files install.sh noted, the OWL templates.
    for folder in app app.previous app.new app.swap; do
        if [[ -d $here/$folder ]]; then rm -rf -- "${here:?}/$folder"; removed+="
  $here/$folder"; fi
    done
    if [[ -f $here/.owl-installed-files ]]; then
        while IFS= read -r entry; do
            case $entry in */killzone-shadowfall-owl.desktop|*/"Killzone Shadow Fall OWL.desktop")
                if [[ -f $entry ]]; then rm -f -- "$entry"; removed+="
  $entry"; fi;;
            esac
        done < "$here/.owl-installed-files"
    fi
    entry=${XDG_DATA_HOME:-$HOME/.local/share}/applications/killzone-shadowfall-owl.desktop
    if [[ -f $entry ]]; then rm -f -- "$entry"; removed+="
  $entry"; fi
    for folder in "$HOME/.local/share/Steam" "$HOME/.steam/steam" "$HOME/.var/app/com.valvesoftware.Steam/.local/share/Steam"; do
        for entry in "$folder"/controller_base/templates/controller_*_owl_*.vdf; do
            if [[ -f $entry ]]; then rm -f -- "$entry"; removed+="
  $entry"; fi
        done
    done
    if [[ $answer == all && -d $here/user ]]; then rm -rf -- "${here:?}/user"; removed+="
  $here/user (your settings, saves, shader cache and logs)"; fi
    rm -f -- "$here/README-Linux.md" "$here/VERSION.txt" "$here/.owl-installed-files" "$here/undo-update.sh" "$here/uninstall.sh"
    rmdir -- "$here" 2>/dev/null || true

    kept=''
    [[ -d $here/user ]] && kept="

Kept: $here/user (your settings, saves, shader cache and logs). Delete that folder yourself when you no longer want them; installing OWL again finds them there."
    tell "Killzone Shadow Fall OWL is removed.

Removed:$removed$kept

Still yours to do: in Steam, right-click the Killzone Shadow Fall tile > Manage > Remove non-Steam game from your library. Your copy of the game was never touched."
}
main "$@"; exit
