#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds out/fsr41/: FSR 4.1.1 for Linux as one library, from fsr4-vk (GPL-3.0-only, a fixed commit) and the
# model in AMD's own file (FidelityFX SDK 2.3.0; its licence lists that file as MIT), with the licences.
# The packages take it from there (packaging/linux/build-kzsf-folder.sh). Nothing of it is in this repository.
#   packaging/linux/container.sh bash tools/fsr41_build.sh
# Needs git, curl, unzip, cmake, a C++20 compiler, llvm-objdump and Python with zstandard.
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
commit=b0125ea9798633750f83ebabbc00279bcb49d8dd
source_url=https://github.com/Astyyyyy/fsr4-vk
sdk_url=https://github.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/releases/download/v2.3.0/FidelityFX-Samples-v2.3.0-prebuilt.zip
sdk_sha=f90890b9323bb2f4f2404ac4cdc9395e8495ecdac6f7aa0bcdf1ad1848422273
dll=Samples/Upscalers/FidelityFX_FSR/dx12/x64/Release/amd_fidelityfx_upscaler_dx12.dll
name=amd_fidelityfx_upscaler_vk.so
python=${PYTHON:-python3}
work=$PWD/out/fsr4-vk
mkdir -p "$work/sdk" out/fsr41

[[ -d $work/src/.git ]] || git clone "$source_url" "$work/src"
git config --global --add safe.directory '*' 2>/dev/null || true
git -C "$work/src" checkout -q "$commit"
git -C "$work/src" submodule update --init --recursive -q
zip=$work/sdk/$(basename "$sdk_url")
[[ -f $zip ]] || { curl -fL -o "$zip.part" "$sdk_url" && mv "$zip.part" "$zip"; }
echo "$sdk_sha  $zip" | sha256sum -c --quiet
unzip -qo -j "$zip" "$dll" -d "$work/sdk"

cd "$work/src"
"$python" tools/setup.py --dll "$work/sdk/$(basename "$dll")"
FSR4_BUILD_JOBS=${FSR4_BUILD_JOBS:-$(nproc)} bash tools/build/linux.sh -DPython3_EXECUTABLE="$(command -v "$python")"
cd - >/dev/null
install -m755 "$work/src/build/linux/$name" "out/fsr41/$name"
strip --strip-unneeded "out/fsr41/$name"
mkdir -p out/fsr41/licenses
cp -r "$work/src/LICENSE" "$work/src/THIRD_PARTY_NOTICES.md" "$work/src/LICENSES" out/fsr41/licenses/
cat > out/fsr41/licenses/SOURCE.txt <<TEXT
$name is FSR 4.1.1 for Vulkan, built from fsr4-vk (GPL-3.0-only), unchanged:

  $source_url
  commit $commit (with its submodules)

The model and shaders in it come from AMD's FidelityFX SDK 2.3.0 (MIT for that file, see LICENSES/):

  $sdk_url
  $dll

To build the same: tools/fsr41_build.sh in the source of this port.
TEXT
ls -l "out/fsr41/$name"
