#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds dist/KillzoneShadowFall-<version>-x86_64.AppImage from the folder package (build-kzsf-folder.sh),
# so both hold the same files. Run it in the build container: packaging/linux/container.sh
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
bash packaging/linux/build-kzsf-folder.sh
stage=$(ls -d out/kzsf-folder/KillzoneShadowFall-*/ | head -1)
label=$(sed -n 's/^package: *//p' "$stage/VERSION.txt")
# A new folder each time: nothing of an older package can stay in it.
appdir=$(mktemp -d -p "$PWD/out" AppDir.XXXXXX)
chmod 755 "$appdir"
share=$appdir/usr/share/killzone-shadowfall
mkdir -p "$appdir/usr/share"
cp -a "$stage/app" "$share"
cp "$stage/README-Linux.md" "$share/"
install -m755 packaging/linux/appimage/AppRun "$appdir/AppRun"
install -m644 packaging/linux/kzsf/recomplauncher.json "$appdir/recomplauncher.json"
install -m644 packaging/linux/kzsf/kzsf.desktop "$appdir/killzone-shadowfall.desktop"
install -m644 launcher/kzsf.png "$appdir/killzone-shadowfall.png"
ln -sf killzone-shadowfall.png "$appdir/.DirIcon"
tool=${APPIMAGETOOL:-$(command -v appimagetool || true)}
if [[ -z $tool ]]; then
    tool=out/appimagetool-x86_64.AppImage
    if [[ ! -x $tool ]]; then
        curl -fL -o "$tool" https://github.com/AppImage/appimagetool/releases/download/continuous/appimagetool-x86_64.AppImage
        chmod +x "$tool"
    fi
fi
mkdir -p dist
output=dist/KillzoneShadowFall-$label-x86_64.AppImage
ARCH=x86_64 "$tool" --appimage-extract-and-run "$appdir" "$output.new"
mv -f "$output.new" "$output"
(cd dist && sha256sum "$(basename "$output")" > "$(basename "$output").sha256")
ls -lh "$output"
