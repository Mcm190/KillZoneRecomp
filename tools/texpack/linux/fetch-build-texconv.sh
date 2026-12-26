#!/usr/bin/env bash
# Downloads the sources OWL's Linux texconv is built from, checks their SHA-256, and builds out/texconv
# (packaging/linux/build-kzsf.sh ships it in bin/ for the launcher's AI texture pack builder).
#   bash tools/texpack/linux/fetch-build-texconv.sh [work dir]
# Needs curl, tar, cmake, ninja, g++, python3, glslang (glslang-tools), the Vulkan headers (libvulkan-dev),
# libpng (libpng-dev) and DirectX-Headers (directx-headers-dev); packaging/linux/ci-deps.sh installs them.
set -euo pipefail
cd -- "$(dirname -- "$0")/../../.."
work=$(realpath -m "${1:-out/texconv-work}")
# DirectXTex may2026 is the release of the Windows texconv.exe (launcher/kzsf_texpack.py TEXCONV).
sources=(
    "https://github.com/microsoft/DirectXTex/archive/refs/tags/may2026.tar.gz DirectXTex-may2026.tar.gz 204ae68a66fb15d87867d836efbac9ae5aa799ca2a1867024d96a8168fa3651f"
    "https://github.com/microsoft/DirectXMath/archive/refs/tags/jun2026.tar.gz DirectXMath-jun2026.tar.gz cb46002679b16a25fd11d0a2a13f6a7c7bf9c51bf04258fb5485e5b839da8474"
    "https://raw.githubusercontent.com/dotnet/runtime/v9.0.2/src/coreclr/pal/inc/rt/sal.h sal.h e26ee611231a859b5a800eb2e1606e7ca03b8e3981d7c98cf1ca20c89b658b68"
)
mkdir -p "$work/dl"
for entry in "${sources[@]}"; do
    read -r url name sha <<< "$entry"
    file=$work/dl/$name
    if [[ ! -f $file ]] || ! echo "$sha  $file" | sha256sum -c --status; then
        curl -fsSL --retry 3 -o "$file.part" "$url"
        echo "$sha  $file.part" | sha256sum -c --status || { echo "$name: SHA-256 mismatch" >&2; rm -f "$file.part"; exit 1; }
        mv "$file.part" "$file"
    fi
done
rm -rf "$work/src"
mkdir -p "$work/src"
tar -xzf "$work/dl/DirectXTex-may2026.tar.gz" -C "$work/src"
tar -xzf "$work/dl/DirectXMath-jun2026.tar.gz" -C "$work/src"
bash tools/texpack/linux/build-texconv.sh "$work/src/DirectXTex-may2026" "$work/src/DirectXMath-jun2026" \
    "$work/dl/sal.h" "$work/build"
install -m755 "$work/build/texconv" out/texconv
echo "Built $PWD/out/texconv"
