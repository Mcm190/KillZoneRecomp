#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds dist/KillzoneShadowFall-OWL-<version>-linux-x86_64.tar.gz: OWL for Linux as one folder with an
# install script (packaging/linux/kzsf-folder/). No administrator rights, no AppImage tools, no FUSE.
#   bash build.sh                                         (Ubuntu 24.04: packaging/linux/ci-deps.sh)
#   bash tools/texpack/linux/fetch-build-texconv.sh       (optional: the AI texture pack's converter)
#   bash tools/texpack/linux/fetch-build-realesrgan.sh    (optional: OWL's faster upscaler build)
#   bash packaging/linux/build-kzsf-folder.sh
# OWL_PACKAGE_LABEL names the archive when it is not a release (default: OWL_VERSION of the launcher).
#
# What is inside, and why it is built this way:
#   app/                  the program. The launcher is frozen with PyInstaller, as on Windows, so players need
#                         no Python, Pillow or Tk; run.py and the preparation scripts run inside it.
#   app/lib/              the libraries the game needs that a desktop does not have (SDL3, FFmpeg, ...). The
#                         game finds them through RUNPATH ($ORIGIN), never LD_LIBRARY_PATH, so the Vulkan
#                         driver and the programs the launcher starts never load them. glibc, libstdc++, the
#                         Vulkan loader and driver, the display and the sound libraries are the system's.
#   install.sh, undo-update.sh, uninstall.sh, README-Linux.md
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
[[ -f out/gow3-probe && -f out/gpu/libgow3gpu.so && -f out/kz_texextract ]] || { echo 'Build first: bash build.sh' >&2; exit 1; }
command -v patchelf >/dev/null || { echo 'Need patchelf' >&2; exit 1; }

version=$(sed -n "s/^OWL_VERSION = '\\([^']*\\)'.*/\\1/p" launcher/kzsf_launcher.py)
[[ -n $version ]] || { echo 'Could not read OWL_VERSION from launcher/kzsf_launcher.py' >&2; exit 1; }
label=${OWL_PACKAGE_LABEL:-$version}
name=KillzoneShadowFall-OWL-$label-linux-x86_64
frozen='Killzone Shadow Fall'
stage=out/kzsf-folder
root=$stage/$name
app=$root/app
rm -rf -- "$stage"
mkdir -p "$app/bin/gpu" "$app/lib" "$app/launcher" "$app/patches" "$app/warmup" "$app/tools/texpack" \
         "$app/multiplayer/server/fixtures" "$app/licenses"

# -- the launcher, frozen (the Windows package's list of modules, without the Windows-only ones) ------------
python=${PYTHON:-}
if [[ -z $python ]]; then
    if [[ -x out/venv/bin/python ]]; then python=$PWD/out/venv/bin/python; else python=$(command -v python3 || true); fi
fi
[[ -n $python ]] && "$python" -c 'import PyInstaller, PIL, tkinter, iced_x86' 2>/dev/null || {
    echo "Need PyInstaller, Pillow, tkinter and iced-x86 in ${python:-python3} (packaging/linux/ci-deps.sh makes out/venv)" >&2
    exit 1
}
hidden=()
for module in argparse base64 collections hashlib json re shutil socket struct tempfile threading uuid \
              xml.etree.ElementTree urllib.request ctypes.wintypes iced_x86 \
              asyncio ssl http.server http.client http.cookies ipaddress csv zipfile zlib gzip secrets \
              dataclasses copy datetime queue urllib.parse email.parser contextlib concurrent.futures \
              PIL.Image PIL.ImageStat functools binascii io shlex stat time \
              tkinter tkinter.filedialog \
              kzsf_web kzsf_browser kzsf_health kzsf_trophy_page kzsf_undo; do
    hidden+=(--hidden-import "$module")
done
"$python" -m PyInstaller --noconfirm --clean --log-level WARN --copy-metadata pillow \
    --name "$frozen" --distpath out/kzsf-folder-pyi-dist --workpath out/kzsf-folder-pyi-work \
    --specpath out/kzsf-folder-pyi-work --paths "$PWD/launcher" --paths "$PWD/scripts" --paths "$PWD/multiplayer" \
    --add-data "$PWD/launcher/web:web" --add-data "$PWD/launcher/data:data" "${hidden[@]}" \
    "$PWD/launcher/kzsf_launcher.py"
[[ -x "out/kzsf-folder-pyi-dist/$frozen/$frozen" ]] || { echo 'PyInstaller did not produce the launcher' >&2; exit 1; }
cp -r "out/kzsf-folder-pyi-dist/$frozen/." "$app/"
cp launcher/kzsf.png "$app/launcher/"

# -- the game and its tools ------------------------------------------------------------------------------------
install -m755 out/gow3-probe "$app/bin/KillzoneShadowFall"
install -m755 out/gow3-gpu-capabilities "$app/bin/"
install -m755 out/gpu/libgow3gpu.so "$app/bin/gpu/"
install -m755 out/kz_texextract "$app/bin/"
# AI texture packs: OWL's converter and OWL's upscaler build (static files); the launcher downloads only
# Real-ESRGAN's release for its models. Without them the launcher says what is missing.
texture_tools=''
for tool in texconv realesrgan-ncnn-vulkan; do
    if [[ -x out/$tool ]]; then
        install -m755 "out/$tool" "$app/bin/"; texture_tools+=" $tool"
    else
        echo "warning: out/$tool is missing (tools/texpack/linux/fetch-build-*.sh): AI texture packs are limited" >&2
    fi
done
cp tools/texpack/build_pack.py tools/texpack/README.md "$app/tools/texpack/"
cp -r scripts "$app/"
cp multiplayer/*.py multiplayer/README.md "$app/multiplayer/"
cp multiplayer/server/fixtures/* "$app/multiplayer/server/fixtures/"
for source in multiplayer/server/*.py; do
    [[ $(basename "$source") == test_* ]] || cp "$source" "$app/multiplayer/server/"
done
cp run.py LICENSE "$app/"
# The shader warm-up list and where its shaders are in the player's own game files (no game code).
cp warmup/variants.list.gz warmup/ship-locations.tsv "$app/warmup/"
cp patches/Killzone_Shadow_Fall.xml "$app/patches/"
# The Steam Deck profile, merged once into user/ on a Steam Deck (kzsf.sh: a Valve board named Jupiter or Galileo);
# measured on a Deck LCD on 2026-12-27.
install -m644 packaging/deck/deck-profile.ini packaging/deck/deck-launcher.json packaging/deck/apply-profile.py "$app/"
install -m755 packaging/linux/kzsf-folder/kzsf.sh "$app/"

# FSR 4: the fixed and faster passes (tools/fsr4_optimize.sh). A tree that already has the 24 passes is not
# asked to download again; the launcher downloads the rest of AMD's model next to them at first use.
opt_count=$(find fsr4_shaders/opt -maxdepth 1 -name '*.spv' 2>/dev/null | wc -l || true)
if [[ $opt_count != 24 ]] && command -v spirv-cross >/dev/null && command -v glslangValidator >/dev/null; then
    bash tools/fetch_fsr4_assets.sh || true
    opt_count=$(find fsr4_shaders/opt -maxdepth 1 -name '*.spv' 2>/dev/null | wc -l || true)
fi
if [[ $opt_count == 24 ]]; then
    mkdir -p "$app/fsr4_shaders/opt"
    cp fsr4_shaders/opt/*.spv "$app/fsr4_shaders/opt/"
    cp fsr4_shaders/LICENSE-FSR4-v07.txt "$app/fsr4_shaders/"
else
    echo "warning: fsr4_shaders/opt holds $opt_count of 24 passes: FSR 4 uses the launcher's download only" >&2
fi
find "$root" -name __pycache__ -prune -exec rm -r {} +

# -- libraries: everything a desktop does not have, found through RUNPATH ----------------------------------------
excluded='^(ld-linux.*|libc|libm|libdl|librt|libpthread|libresolv|libutil|libnsl|libanl|libvulkan|libGL|libGLX|libGLdispatch|libEGL|libOpenGL|libgbm|libdrm.*|libX11|libX11-xcb|libxcb.*|libXau|libXdmcp|libXext|libXfixes|libXrender|libXi|libXcursor|libXrandr|libwayland-.*|libasound|libudev|libpulse.*|libfontconfig|libfreetype|libOpenCL|libva.*|libvdpau|libvpl|libnvidia-.*|libcuda|libz|libstdc\+\+|libgcc_s|libdbus-1|libsystemd)\.so'
declare -A seen
bundle() {
    local line lib base deps
    deps=$(ldd "$1") || true
    if grep -q 'not found' <<<"$deps"; then
        echo "Missing shared libraries for $1:" >&2; grep 'not found' <<<"$deps" >&2; exit 1
    fi
    while read -r line; do
        lib=$(awk '/=> \//{print $3}' <<<"$line"); [[ -n $lib ]] || continue
        base=$(basename -- "$lib"); [[ ${seen[$base]:-} ]] && continue; seen[$base]=1
        [[ $base =~ $excluded || $base == libgow3gpu.so ]] && continue
        install -m755 "$lib" "$app/lib/$base"
        bundle "$lib"
    done <<<"$deps"
}
dynamic() { readelf -d "$1" 2>/dev/null | grep -q NEEDED; }   # the texture tools are static files
bundle out/gpu/libgow3gpu.so
bundle out/gow3-probe
for tool in gow3-gpu-capabilities kz_texextract; do
    if dynamic "out/$tool"; then
        bundle "out/$tool"
        patchelf --set-rpath '$ORIGIN/../lib' "$app/bin/$tool"
    fi
done
for lib in "$app"/lib/*.so*; do patchelf --set-rpath '$ORIGIN' "$lib"; done
patchelf --set-rpath '$ORIGIN/gpu:$ORIGIN/../lib' "$app/bin/KillzoneShadowFall"
patchelf --set-rpath '$ORIGIN/../../lib' "$app/bin/gpu/libgow3gpu.so"
# Debug information stays out of the package (out/ keeps it for reading crash logs).
strip --strip-debug "$app/bin/KillzoneShadowFall" "$app/bin/gpu/libgow3gpu.so"
find "$app/lib" -name '*.so*' -exec strip --strip-unneeded {} + 2>/dev/null || true

# The newest glibc symbol in the folder is the oldest glibc a player can have. Ubuntu 24.04 (2.39) is the
# reference: SteamOS 3.7, Bazzite / Fedora 40+, Debian 13 and Ubuntu 24.04 or newer.
max_glibc=${KZSF_MAX_GLIBC:-2.39}
need=$(find "$app" -type f \( -name '*.so*' -o -perm -u+x \) -exec objdump -T {} + 2>/dev/null |
       grep -o 'GLIBC_2\.[0-9.]*' | sed 's/GLIBC_//' | sort -uV | tail -1 || true)
if [[ -n $need && $(printf '%s\n' "$need" "$max_glibc" | sort -V | tail -1) != "$max_glibc" ]]; then
    echo "The package needs glibc $need, newer than $max_glibc: build on Ubuntu 24.04 or set KZSF_MAX_GLIBC" >&2
    exit 1
fi
need_cxx=$(objdump -T "$app/bin/gpu/libgow3gpu.so" 2>/dev/null | grep -o 'GLIBCXX_3\.[0-9.]*' | sed 's/GLIBCXX_//' | sort -uV | tail -1 || true)
cpu=$(grep -o 'GOW3_CPU:STRING=[a-z0-9-]*' out/gpu/CMakeCache.txt 2>/dev/null | cut -d= -f2 || true)

# -- the files beside app/ -----------------------------------------------------------------------------------
install -m755 packaging/linux/kzsf-folder/install.sh packaging/linux/kzsf-folder/undo-update.sh \
              packaging/linux/kzsf-folder/uninstall.sh "$root/"
install -m644 packaging/linux/kzsf-folder/README-Linux.md "$root/"
case ${need_cxx:-} in    # the GCC release whose libstdc++ first had that version
    3.4.30) gcc='GCC 12';; 3.4.31) gcc='GCC 13.1';; 3.4.32) gcc='GCC 13.2';; 3.4.33) gcc='GCC 14';; 3.4.34) gcc='GCC 15';; *) gcc='';;
esac
commit=$(git rev-parse --short=7 HEAD 2>/dev/null || echo unknown)
# The build itself patches the fsr-vulkan submodule's files: a submodule's own edits are not "local changes".
[[ -z $(git status --porcelain --untracked-files=no --ignore-submodules=dirty 2>/dev/null) ]] || commit+=' (with local changes)'
cat > "$root/VERSION.txt" <<VERSION
Killzone Shadow Fall OWL for Linux
package:   $label
launcher:  OWL $version
source:    $commit
built:     $(date -u '+%Y-%m-%d %H:%M UTC') on $(. /etc/os-release && echo "$PRETTY_NAME")
needs:     x86-64 Linux, glibc ${need:-?} or newer, libstdc++ with GLIBCXX_${need_cxx:-?}${gcc:+ ($gcc)} or newer, a Vulkan 1.3 driver
cpu:       ${cpu:-generic}
libraries: $(ls "$app/lib" | wc -l) in app/lib
texture pack tools:${texture_tools:- none}
VERSION
cp "$root/VERSION.txt" "$app/"
{
    echo 'Libraries in app/lib are unmodified copies from the build system (Ubuntu 24.04 packages, and SDL3 built'
    echo 'from its release source); their licences are the ones of those projects. The launcher in app/ is OWL'
    echo "frozen with PyInstaller: its _internal/ folder holds Python and the Python packages it uses (Pillow,"
    echo 'iced-x86, Tcl/Tk). bin/texconv is built from Microsoft DirectXTex and DirectXMath (MIT);'
    echo 'bin/realesrgan-ncnn-vulkan from Real-ESRGAN-ncnn-vulkan (MIT) and ncnn (BSD 3-Clause).'
    echo
    ls "$app/lib"
} > "$app/licenses/THIRD-PARTY-Linux.txt"
[[ -f gpu/third_party/fonts/LICENSE-NotoSans.txt ]] && cp gpu/third_party/fonts/LICENSE-NotoSans.txt "$app/licenses/"

# No game files and nothing a player made (saves, caches, settings, logs) may ship.
forbidden=$(find "$root" \( -iname eboot.bin -o -iname sce_module -o -iname sce_sys -o -iname savedata \
    -o -iname user -o -iname cache -o -iname '*.log' -o \( -iname '*.ini' -not -name deck-profile.ini \) \
    -o -iname launcher.json -o -iname '*.pkg' -o -iname '*.sprx' -o -iname '*.prx' \
    -o \( -iname '*.spv' -not -path "$app/fsr4_shaders/opt/*" \) \) -print)
if [[ -n $forbidden ]]; then
    echo 'Package holds files that must not ship:' >&2; echo "$forbidden" >&2; exit 1
fi

echo "Minimum glibc ${need:-?}, GLIBCXX ${need_cxx:-?}; libraries bundled: $(ls "$app/lib" | wc -l); CPU target: ${cpu:-generic}"
mkdir -p dist
archive=dist/$name.tar.gz
tar -C "$stage" --owner=0 --group=0 --numeric-owner -czf "$archive.new" "$name"
mv -f "$archive.new" "$archive"
(cd dist && sha256sum "$name.tar.gz" > "$name.tar.gz.sha256")
ls -lh "$archive" "$archive.sha256"
cat "$archive.sha256"
