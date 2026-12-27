#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Installs or updates Killzone Shadow Fall OWL for you alone. No administrator rights; nothing outside your
# home folder is touched; Steam is not touched (the launcher's "Add to Steam" does that when you ask).
#
#   Where:  ~/Games/KillzoneShadowFall-OWL        (OWL_INSTALL_DIR=<folder> picks another place)
#   What:   app/            the program (an update replaces it)
#           app.previous/   the program an update replaced (undo-update.sh puts it back)
#           user/           your settings, saves, shader cache, logs and texture packs: never touched here
#           a menu entry "Killzone Shadow Fall OWL" and, when you have a Desktop folder, an icon on it
#
# Double-click it (choose "Execute" / "Run"), or in a terminal:  bash install.sh
set -euo pipefail
here=$(dirname -- "$(readlink -f -- "$0")")
target=${OWL_INSTALL_DIR:-$HOME/Games/KillzoneShadowFall-OWL}
title='Killzone Shadow Fall OWL'

tell() {    # on the terminal, and in a window when started by a double-click
    printf '%s\n' "$1"
    [[ -t 1 || -n ${OWL_NO_DIALOGS:-} || -z ${DISPLAY:-}${WAYLAND_DISPLAY:-} ]] && return 0
    if command -v kdialog >/dev/null; then kdialog --title "$title" --msgbox "$1" 2>/dev/null || true
    elif command -v zenity >/dev/null; then zenity --info --no-markup --title "$title" --text "$1" 2>/dev/null || true
    fi
}
fail() { tell "$1"; exit 1; }
running_from() {    # is a program of this folder running (the game or the launcher)?
    local exe
    for exe in /proc/[0-9]*/exe; do
        [[ $(readlink -- "$exe" 2>/dev/null) == "$1"/* ]] && return 0
    done
    return 1
}
field() { sed -n "s/^$1: *//p" "$2" 2>/dev/null | head -1; }

[[ -x $here/app/kzsf.sh && -f $here/VERSION.txt ]] ||
    fail "install.sh must stay in the unpacked folder, beside app/ and VERSION.txt. Unpack the archive again and start install.sh there."
[[ $(uname -m) == x86_64 ]] || fail "This build is for 64-bit Intel/AMD PCs (x86-64). This PC reports: $(uname -m)."
new=$(field package "$here/VERSION.txt")
[[ $(readlink -f -- "$target") != "$here" ]] || fail "This folder is the installed copy. To update, unpack the new archive somewhere else (Downloads) and start its install.sh."

# The game's own start-up check: does it load with this system's libraries? Its working files go to a
# folder that is removed again, not to your home folder.
scratch=$(mktemp -d)
check=$(GOW3_GPU_USER_DIR="$scratch" XDG_DATA_HOME="$scratch" "$here/app/bin/KillzoneShadowFall" --cpu-features 2>&1) || {
    rm -rf -- "$scratch"
    fail "The game cannot start on this system:

$(printf '%s\n' "$check" | head -4)

It needs $(field needs "$here/VERSION.txt").
Nothing was installed or changed."
}
rm -rf -- "$scratch"

# The folder's real name (a home folder can be a link, as /home is on Bazzite): running programs report that one.
if [[ -d $target/app ]] && running_from "$(readlink -f -- "$target/app")"; then
    fail "Killzone Shadow Fall OWL is running. Close the game and the launcher's browser tab, wait a few seconds, then start install.sh again. Nothing was changed."
fi

old=''
[[ -d $target/app ]] && old=$(field package "$target/app/VERSION.txt")
mkdir -p -- "$target"
# The new program is copied completely before the old one moves away: a full disk leaves the old one working.
rm -rf -- "$target/app.new"
cp -a -- "$here/app" "$target/app.new" || { rm -rf -- "$target/app.new"; fail "Copying to $target failed (is the disk full?). Nothing was changed."; }
if [[ -d $target/app ]]; then
    rm -rf -- "$target/app.previous"
    mv -- "$target/app" "$target/app.previous"
fi
mv -- "$target/app.new" "$target/app"
# What the launcher downloaded into the old program folder comes along: the FSR 4 model and the texture pack tools.
if [[ -d $target/app.previous ]]; then
    if [[ -d $target/app.previous/fsr4_shaders ]]; then
        mkdir -p -- "$target/app/fsr4_shaders"
        cp -a --update=none -- "$target/app.previous/fsr4_shaders/." "$target/app/fsr4_shaders/" 2>/dev/null ||
            cp -an -- "$target/app.previous/fsr4_shaders/." "$target/app/fsr4_shaders/" 2>/dev/null || true
    fi
    for folder in "$target/app.previous/tools"/*/; do
        [[ -d $folder && $(basename -- "$folder") != texpack ]] || continue
        [[ -e $target/app/tools/$(basename -- "$folder") ]] || cp -a -- "$folder" "$target/app/tools/" 2>/dev/null || true
    done
fi
install -m755 "$here/undo-update.sh" "$here/uninstall.sh" "$target/"
install -m644 "$here/README-Linux.md" "$here/VERSION.txt" "$target/"
mkdir -p -- "$target/user"

# The menu entry, and the same on the Desktop when there is one.
apps=${XDG_DATA_HOME:-$HOME/.local/share}/applications
entry=$apps/killzone-shadowfall-owl.desktop
quoted=$(printf '%s' "$target/app/kzsf.sh" | sed 's/[\\"`$]/\\\\&/g')
mkdir -p -- "$apps"
cat > "$entry" <<ENTRY
[Desktop Entry]
Type=Application
Name=Killzone Shadow Fall OWL
Comment=Settings and start (you need your own copy of the game)
Exec="$quoted"
Icon=$target/app/launcher/kzsf.png
Categories=Game;
Terminal=false
StartupWMClass=killzone-shadowfall-owl
ENTRY
chmod 755 -- "$entry"
desktop=$(xdg-user-dir DESKTOP 2>/dev/null || true)
[[ -n $desktop && $desktop != "$HOME" && $desktop != "$HOME/" ]] || desktop=$HOME/Desktop
icon=''
if [[ -d $desktop && -w $desktop ]]; then
    icon="$desktop/Killzone Shadow Fall OWL.desktop"
    install -m755 "$entry" "$icon"
    command -v gio >/dev/null && gio set "$icon" metadata::trusted true 2>/dev/null || true
fi
printf '%s\n' "$entry" ${icon:+"$icon"} > "$target/.owl-installed-files"

if [[ -n $old ]]; then
    tell "Updated: OWL $old -> $new

Folder: $target
Your settings, saves, shader cache and logs (the user folder) were not touched.
The version you had is kept: undo-update.sh in that folder puts it back.

Start it as before: the menu entry or Desktop icon \"Killzone Shadow Fall OWL\", or its tile in Steam."
else
    tell "Installed: OWL $new

Folder: $target

1. Open \"Killzone Shadow Fall OWL\" from the application menu (Games) or the Desktop icon. The launcher opens in your web browser.
2. Choose the folder of your own copy of the game (version 01.81) and press PLAY. The first start prepares the shaders: a few minutes.
3. For Steam and Game Mode: close Steam, then in the launcher: Advanced > Add to Steam.

README-Linux.md in that folder has update, undo and where your files are."
fi
