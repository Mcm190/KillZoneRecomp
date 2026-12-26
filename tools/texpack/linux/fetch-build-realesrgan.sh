#!/usr/bin/env bash
# Downloads the sources of realesrgan-ncnn-vulkan and of a current ncnn, checks their SHA-256, and builds
# out/realesrgan-ncnn-vulkan: the same upscaler and the same x4plus models as the 2022 release
# (launcher/kzsf_texpack.py REALESRGAN_LINUX), on an ncnn that runs the convolutions on the GPU's matrix
# units through VK_KHR_cooperative_matrix (RDNA 4 WMMA, NVIDIA tensor cores). The 2022 release's ncnn
# predates that and does them on the shader cores.
# Measured on an RX 9070 XT (RADV, Mesa 26.3.2), 60 game textures, x4plus: 218 s with the 2022 release,
# 124 s with this build; output against the 2022 release's: 50-78 dB PSNR, mean 58 dB (the 2022 release
# itself differs as much between an RTX 4090 and the RX 9070 XT).
#   bash tools/texpack/linux/fetch-build-realesrgan.sh [work dir]
# Needs curl, tar, python3, cmake, ninja, g++, the Vulkan headers (libvulkan-dev), glslang (glslang-tools)
# and libwebp-dev; packaging/linux/ci-deps.sh installs them. The models are not built here: the launcher
# takes them from the release archive it downloads.
set -euo pipefail
cd -- "$(dirname -- "$0")/../../.."
work=$(realpath -m "${1:-out/realesrgan-work}")
# 37026f4 is the commit of the 20220424 release; ncnn 20261020 is the newest ncnn release (2026-12-26).
esr_commit=37026f49824c5cf84062e7c6a5dd71445dcf610f
sources=(
    "https://github.com/xinntao/Real-ESRGAN-ncnn-vulkan/archive/$esr_commit.tar.gz Real-ESRGAN-ncnn-vulkan-37026f4.tar.gz 459bcc0d18d4bb9adde7e6f6c8c1c3e3a46989cd09c0120f6db90127ccae5e78"
    "https://github.com/Tencent/ncnn/releases/download/20261020/ncnn-20261020-full-source.zip ncnn-20261020-full-source.zip 699d9acc67489eee0993a551ca1ebc247bbf0f4e33babe1dec810e6a9a52b988"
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
rm -rf "$work/src" "$work/build" "$work/ncnn-build" "$work/ncnn"
mkdir -p "$work/src/ncnn"
tar -xzf "$work/dl/Real-ESRGAN-ncnn-vulkan-37026f4.tar.gz" -C "$work/src"
python3 -I -c 'import sys, zipfile; zipfile.ZipFile(sys.argv[1]).extractall(sys.argv[2])' \
    "$work/dl/ncnn-20261020-full-source.zip" "$work/src/ncnn"
esr=$work/src/Real-ESRGAN-ncnn-vulkan-$esr_commit/src
# The 2022 CMakeLists wants glslang's per-target CMake files, which glslang no longer installs; ncnn's
# ncnnConfig.cmake finds glslang itself, so that block goes. Static libraries are looked for after
# project(), which resets CMAKE_FIND_LIBRARY_SUFFIXES (so a -D on the command line does nothing).
python3 -I - "$esr/CMakeLists.txt" <<'PY'
import sys
path = sys.argv[1]
text = open(path).read()
start = text.index('if(USE_SYSTEM_NCNN)\n    set(GLSLANG_TARGET_DIR')
end = text.index('if(USE_SYSTEM_NCNN)\n    find_package(ncnn)')
text = text[:start] + text[end:]
anchor = 'project(realesrgan-ncnn-vulkan)\n'
text = text.replace(anchor, anchor + 'set(CMAKE_FIND_LIBRARY_SUFFIXES .a)\n', 1)
vulkan = 'find_package(Vulkan REQUIRED)\n'   # the loader stays a shared library
assert vulkan in text
text = text.replace(vulkan, 'set(CMAKE_FIND_LIBRARY_SUFFIXES .so)\n' + vulkan + 'set(CMAKE_FIND_LIBRARY_SUFFIXES .a)\n', 1)
open(path, 'w').write(text)
PY
# One file for every distro and the Steam Deck: static libstdc++, libgcc, libgomp and libwebp (with the
# libsharpyuv it needs, linked last); only glibc stays dynamic, and ncnn opens libvulkan.so.1 at run time.
# ncnn is built on its own with all its layers: the 2022 project's own layer list no longer matches ncnn's
# internal dependencies.
static=("-DCMAKE_EXE_LINKER_FLAGS=-static-libstdc++ -static-libgcc" -DCMAKE_CXX_STANDARD_LIBRARIES=-l:libsharpyuv.a)
cmake -S "$work/src/ncnn" -B "$work/ncnn-build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$work/ncnn" -DNCNN_VULKAN=ON -DNCNN_SHARED_LIB=OFF -DNCNN_BUILD_TOOLS=OFF \
    -DNCNN_BUILD_EXAMPLES=OFF -DNCNN_BUILD_TESTS=OFF -DNCNN_BUILD_BENCHMARK=OFF -DNCNN_PYTHON=OFF
ninja -C "$work/ncnn-build" install > /dev/null
cmake -S "$esr" -B "$work/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DUSE_SYSTEM_NCNN=ON \
    -DUSE_SYSTEM_WEBP=ON -Dncnn_DIR="$work/ncnn/lib/cmake/ncnn" "${static[@]}"
ninja -C "$work/build"
if ldd "$work/build/realesrgan-ncnn-vulkan" | grep -q -E "libwebp|libgomp|libstdc"; then
    echo "realesrgan-ncnn-vulkan is not static enough:" >&2; ldd "$work/build/realesrgan-ncnn-vulkan" >&2; exit 1
fi
install -m755 "$work/build/realesrgan-ncnn-vulkan" out/realesrgan-ncnn-vulkan
echo "Built $PWD/out/realesrgan-ncnn-vulkan"
