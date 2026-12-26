#!/usr/bin/env bash
# Builds OWL's texconv for Linux (owl_texconv.cpp on Microsoft's DirectXTex, MIT) into <out>/texconv.
#   build-texconv.sh <DirectXTex source> <DirectXMath source> <sal.h> <out dir>
# Sources as checked on BuserMachine (2026-12-26): DirectXTex tag may2026 (the Windows texconv.exe's
# release), DirectXMath tag jun2026, sal.h from dotnet/runtime v9.0.2 (the file vcpkg's directxmath port
# uses, SHA-512 8085f67b...ee8e). Needs cmake, ninja, g++ (static libgomp), libpng, python3, glslang, the
# Vulkan headers and Microsoft's DirectX-Headers (Ubuntu: directx-headers-dev, which has no CMake config: one
# is written below). fetch-build-texconv.sh downloads the sources (SHA-256 pinned) and runs this.
set -euo pipefail
[[ $# == 4 ]] || { echo "usage: $0 <DirectXTex source> <DirectXMath source> <sal.h> <out dir>" >&2; exit 2; }
tex=$(realpath "$1"); math=$(realpath "$2"); sal=$(realpath "$3"); out=$(realpath -m "$4")
here=$(cd "$(dirname "$0")" && pwd)
prefix=$out/prefix
mkdir -p "$prefix/include" "$prefix/lib/cmake/directx-headers"
cmake -S "$math" -B "$out/directxmath" -G Ninja -DCMAKE_INSTALL_PREFIX="$prefix" -DBUILD_TESTING=OFF > /dev/null
cmake --install "$out/directxmath" > /dev/null
# dotnet's sal.h defines the legacy SAL macro __valid, a name GCC 14's libstdc++ uses
# (bits/parse_numbers.h); DirectXMath and DirectXTex use only the _In_-style annotations.
install -m 644 "$sal" "$prefix/include/sal_dotnet.h"
printf '%s\n' '#pragma once' '#include "sal_dotnet.h"' '#undef __valid' > "$prefix/include/sal.h"
if [[ ! -f /usr/lib/x86_64-linux-gnu/cmake/directx-headers/directx-headers-config.cmake ]]; then
    cat > "$prefix/lib/cmake/directx-headers/directx-headers-config.cmake" <<'CFG'
# Distro DirectX-Headers with pkg-config only: the upstream target, header-only use.
if(NOT TARGET Microsoft::DirectX-Headers)
  add_library(Microsoft::DirectX-Headers INTERFACE IMPORTED)
  set_target_properties(Microsoft::DirectX-Headers PROPERTIES
    INTERFACE_INCLUDE_DIRECTORIES "/usr/include;/usr/include/wsl/stubs;/usr/include/directx")
endif()
set(directx-headers_FOUND TRUE)
CFG
fi
cmake -S "$here" -B "$out/build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=gcc \
    -DCMAKE_CXX_COMPILER=g++ -DDIRECTXTEX_DIR="$tex" -DCMAKE_PREFIX_PATH="$prefix" > /dev/null
ninja -C "$out/build" texconv > /dev/null
cp "$out/build/texconv" "$out/texconv"
echo "Built $out/texconv"
