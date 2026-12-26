#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
mkdir -p out
# Windows: MSYS2 CLANG64 (packages in packaging/windows/README.md). The GPU library is static
# there and CMake links gow3-probe.exe as well; LTO off by default (no gain measured). PGO
# (GOW3_PGO: generate = instrumented build in out/gpu-pgo writing pgo/*.profraw while the game
# runs; use = build with pgo/kzsf.profdata, merged from them; default use when that file exists).
case $(uname -s) in
MINGW*|MSYS*)
    # shellcheck source=msys2-env.sh
    source ./msys2-env.sh
    for tool in clang cmake ninja pkg-config; do
        command -v "$tool" >/dev/null || { echo "Need $tool from MSYS2 CLANG64 (packaging/windows/README.md)." >&2; exit 1; }
    done
    if [[ ! -f gpu/third_party/fsr-vulkan/CMakeLists.txt || ! -f gpu/third_party/imgui/imgui.h ||
          ! -f gpu/third_party/xbyak/xbyak/xbyak.h ]]; then
        git submodule update --init --recursive
    fi
    for patch in gpu/patches/fsr-vulkan/*.patch; do
        if ! git -C gpu/third_party/fsr-vulkan apply --reverse --check "$PWD/$patch" 2>/dev/null; then
            git -C gpu/third_party/fsr-vulkan apply "$PWD/$patch"
        fi
    done
    pgo=${GOW3_PGO:-}
    if [[ -z $pgo ]]; then
        if [[ -f pgo/kzsf.profdata ]]; then pgo=use; else pgo=off; fi
    fi
    if [[ $pgo == use && ! -f pgo/kzsf.profdata ]]; then
        if compgen -G 'pgo/*.profraw' >/dev/null; then
            llvm-profdata merge -o pgo/kzsf.profdata pgo/*.profraw
        else
            echo 'GOW3_PGO=use: no pgo/kzsf.profdata nor pgo/*.profraw' >&2; exit 1
        fi
    fi
    # The instrumented build has its own directory: the normal one stays as it was.
    build=out/gpu
    [[ $pgo == generate ]] && build=out/gpu-pgo
    mkdir -p pgo
    cmake -S gpu -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGOW3_PGO="$pgo" \
        -DGOW3_PGO_DIR="$PWD/pgo" -DGOW3_LTO="${GOW3_LTO:-OFF}" -DCMAKE_C_COMPILER=clang \
        -DCMAKE_CXX_COMPILER=clang++ >/dev/null
    echo "GPU library and loader: PGO $pgo, LTO ${GOW3_LTO:-OFF}"
    # Ninja does not see a new profile (the compile flags stay the same): recompile everything
    # when the profile in use changed since the last build, or the build silently keeps the old one.
    stamp="$build/pgo-profile.stamp"
    profile=$pgo
    [[ $pgo == use ]] && profile="use $(md5sum < pgo/kzsf.profdata | cut -d' ' -f1)"
    if [[ -f $stamp && $(cat "$stamp") != "$profile" ]]; then
        echo "Profile changed: recompiling everything"
        ninja -C "$build" -t clean >/dev/null
    fi
    if ! ninja -C "$build" gow3-probe gow3-gpu-capabilities > out/gpu-build.log 2>&1; then
        grep -v '^\[' out/gpu-build.log | tail -40 >&2
        echo 'Build failed (full log: out/gpu-build.log)' >&2; exit 1
    fi
    echo "$profile" > "$stamp"
    if [[ $pgo == generate ]]; then
        echo "Built $PWD/$build/gow3-probe.exe (instrumented: play it, then GOW3_PGO=use bash build.sh)"
        exit 0
    fi
    cp out/gpu/gow3-probe.exe out/gpu/gow3-gpu-capabilities.exe out/
    # Texture pack source reader for the launcher's "Build texture pack" (static: runs on its own).
    clang++ -std=c++20 -O2 -Wall -static tools/texpack/kz_texextract.cpp -o out/kz_texextract.exe
    echo "Built $PWD/out/gow3-probe.exe"
    # --test: every *-test target; http-test and rudp-test run through their loopback peers.
    if [[ ${1:-} == --test ]]; then exec bash tests/run_windows_tests.sh; fi
    exit 0
    ;;
esac
if [[ -z ${CC:-} ]]; then
    CC=$(command -v cc || command -v gcc || true)
    if [[ -z $CC ]]; then
        for candidate in /nix/store/*-gcc-wrapper-*/bin/gcc; do
            if [[ -x $candidate ]]; then CC=$candidate; break; fi
        done
    fi
fi
if [[ -z ${CC:-} ]]; then echo 'Install GCC/Clang or set CC.' >&2; exit 1; fi
# Dependencies come from pkg-config (Vulkan loader/headers, SDL3). On NixOS the
# environment is provided by shell.nix; re-enter it automatically if needed.
if ! { command -v pkg-config >/dev/null && pkg-config --exists vulkan sdl3 && command -v cmake >/dev/null && command -v ninja >/dev/null; }; then
    if [[ -z ${GOW3_IN_NIX_SHELL:-} ]] && command -v nix-shell >/dev/null; then
        exec env GOW3_IN_NIX_SHELL=1 nix-shell shell.nix --run "bash build.sh $*"
    fi
    echo 'Need pkg-config with vulkan and sdl3, cmake and ninja (see shell.nix).' >&2; exit 1
fi
read -r -a includes <<< "$(pkg-config --cflags vulkan sdl3 libavcodec libavutil libswscale libpng)"
read -r -a libraries <<< "$(pkg-config --libs vulkan sdl3 libavcodec libavutil libswscale libpng)"
# GPU library (shadPS4 video core + drivers), built by CMake into out/gpu/libgow3gpu.so.
# GOW3_PGO: generate (instrumented build that writes pgo/ while the game runs), use, off.
# Default: use the profile in pgo/ when there is one. GOW3_LTO=OFF disables link-time optimization.
pgo=${GOW3_PGO:-}
if [[ -z $pgo ]]; then
    if [[ -n $(find pgo -name '*.gcda' -print -quit 2>/dev/null) ]]; then pgo=use; else pgo=off; fi
fi
mkdir -p pgo
# Submodules (git clone --recursive, or: git submodule update --init) and this port's changes
# to FSR-Vulkan (gpu/patches/fsr-vulkan), applied to its working tree once.
if [[ ! -f gpu/third_party/fsr-vulkan/CMakeLists.txt || ! -f gpu/third_party/imgui/imgui.h ]]; then
    git submodule update --init --recursive
fi
for patch in gpu/patches/fsr-vulkan/*.patch; do
    if ! git -C gpu/third_party/fsr-vulkan apply --reverse --check "$PWD/$patch" 2>/dev/null; then
        git -C gpu/third_party/fsr-vulkan apply "$PWD/$patch"
    fi
done
# GOW3_CPU: target CPU, `deck` (Steam Deck: Zen 2, -march=znver2) or any -march name; empty:
# generic x86-64. A targeted build does not start on CPUs without that instruction set.
cpu=${GOW3_CPU:-}
[[ $cpu == deck ]] && cpu=znver2
cpuflags=()
[[ -n $cpu ]] && cpuflags=(-march="$cpu" -mtune="$cpu")
cmake -S gpu -B out/gpu -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGOW3_PGO="$pgo" \
    -DGOW3_LTO="${GOW3_LTO:-ON}" -DGOW3_PGO_DIR="$PWD/pgo" -DGOW3_CPU="$cpu" >/dev/null
echo "GPU library: PGO $pgo, LTO ${GOW3_LTO:-ON}, CPU ${cpu:-generic}"
# A failed GPU build must stop here: an older libgow3gpu.so would otherwise be used silently.
if ! ninja -C out/gpu gow3gpu > out/gpu-build.log 2>&1; then
    grep -v '^\[' out/gpu-build.log | tail -40 >&2
    echo 'GPU library build failed (full log: out/gpu-build.log)' >&2; exit 1
fi
# $ORIGIN/gpu: packaged copies keep the library next to the binary without patching it.
gpu=(-Lout/gpu -lgow3gpu -Wl,-rpath,'$ORIGIN/gpu' -Wl,-rpath,"$PWD/out/gpu" -rdynamic)
runtime=(src/runtime*.c)
# Third-party decoders: compiled once, without this project's -Werror policy.
atrac9=(third_party/LibAtrac9/C/src/*.c)
if [[ ! -f out/libatrac9.a || -n $(find third_party/LibAtrac9/C/src -newer out/libatrac9.a -name '*.c') ]]; then
    rm -rf out/atrac9 && mkdir -p out/atrac9
    for source in "${atrac9[@]}"; do "$CC" -std=c99 -O2 -g -w -c "$source" -o "out/atrac9/$(basename "${source%.c}").o"; done
    ar rcs out/libatrac9.a out/atrac9/*.o
fi
# isa_emulate runs inside guest code: no XMM/YMM.
"$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -mgeneral-regs-only -c src/isa_emulate.c -o out/isa_emulate.o
"$CC" -std=c11 -O2 -g "${cpuflags[@]}" -Wall -Wextra -Werror -pthread -no-pie "${includes[@]}" -I. -Isrc src/probe.c "${runtime[@]}" src/cpu_check.c src/vulkan_smoke.c out/isa_emulate.o src/isa_rewrite.c src/tsc_patch.c src/profiler_win.c out/libatrac9.a -lm -lZydis "${gpu[@]}" "${libraries[@]}" -o out/gow3-probe
echo "Built $PWD/out/gow3-probe"
# GPU check for run.sh (live_resolution=auto): links only the Vulkan loader.
"$CC" -std=c11 -O2 -Wall -Wextra -Werror -Igpu/shadps4 tools/gpu_capabilities.c "${libraries[@]}" -o out/gow3-gpu-capabilities
clang++ -std=c++20 -O2 -Wall -static tools/texpack/kz_texextract.cpp -o out/kz_texextract
if [[ ${1:-} == --test ]]; then
    clang++ -std=c++20 -O2 -g -Wall -Wextra -static tests/test_texextract.cpp -o out/texextract-test
    out/texextract-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread "${includes[@]}" -I. -Isrc tests/test_pad.c "${libraries[@]}" -o out/pad-test
    out/pad-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread "${includes[@]}" -I. -Isrc tests/test_pad_family.c -lm "${libraries[@]}" -o out/pad-family-test
    out/pad-family-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread -I. -Isrc tests/test_runtime.c "${runtime[@]}" out/libatrac9.a -lm "${gpu[@]}" "${libraries[@]}" -o out/runtime-test
    out/runtime-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread -Isrc tests/test_file_mods.c -o out/file-mods-test
    out/file-mods-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread -Isrc tests/test_file_long_paths.c -o out/file-long-paths-test
    out/file-long-paths-test
    # Botzone autostart pages for test runs (GOW3_BOTZONE_AUTO); its served copies go under out/owl-ui.
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread -Isrc tests/test_botzone_auto.c -o out/botzone-auto-test
    (cd out && ./botzone-auto-test)
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread -I. -Isrc tests/test_sema.c "${runtime[@]}" out/libatrac9.a -lm "${gpu[@]}" "${libraries[@]}" -o out/sema-test
    out/sema-test
    "$CC" -std=c11 -D_GNU_SOURCE -O2 -g -Wall -Wextra -Werror -I. -Isrc tests/test_content.c src/runtime_content.c -o out/content-test
    out/content-test
    out/content-test --dlcldr
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread -I. -Isrc tests/test_module_path.c src/runtime_module.c -o out/module-path-test
    out/module-path-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread "${includes[@]}" -I. -Isrc tests/test_mp3.c src/runtime_mp3.c out/libatrac9.a -lm "${libraries[@]}" -o out/mp3-test
    out/mp3-test tests/data/sine.mp3
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread "${includes[@]}" -I. -Isrc tests/test_videodec.c "${libraries[@]}" -o out/videodec-test
    out/videodec-test tests/data/tiny.h264
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -pthread -I. -Isrc tests/test_services.c -o out/services-test
    out/services-test
    # Linux port groundwork (owl-tools/research/LINUX-PORT-PLAN.md); also built by CMake on Windows.
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -Isrc tests/test_owl_platform.c -o out/owl-platform-test
    out/owl-platform-test
    # OWL experiment GOW3_YIELD_SPIN (src/yield_spin.h): the sleep after N yields in a row, off by default.
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -Isrc tests/test_yield_spin.c -o out/yield-spin-test
    out/yield-spin-test
    # The free camera's stub run for real (calls visit(view, refresh), aligned, jumps back): Windows and Linux.
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -Isrc tests/test_free_camera_stub.c -o out/free-camera-stub-test
    out/free-camera-stub-test
    c++ -std=c++20 -O2 -g -Wall -Wextra -Werror -UNDEBUG -Igpu/shadps4 tests/test_proc_memory.cpp -o out/proc-memory-test
    out/proc-memory-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -mbmi -mlzcnt -mmovbe -I. -Isrc tests/test_isa_emulate.c out/isa_emulate.o -o out/isa-emulate-test
    out/isa-emulate-test
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -c src/isa_rewrite.c -I. -Isrc -o out/isa_rewrite.o
    "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -mbmi -mlzcnt -I. -Isrc tests/test_isa_stub.c out/isa_rewrite.o out/isa_emulate.o -o out/isa-stub-test
    out/isa-stub-test tests/data/isa_fixture.bin
    if [[ "$(uname -s)" == MINGW* ]] && grep -q f16c /proc/cpuinfo 2>/dev/null; then
        "$CC" -std=c11 -O2 -g -Wall -Wextra -Werror -I. -Isrc tests/test_isa_f16c.c out/isa_rewrite.o out/isa_emulate.o -o out/isa-f16c-test
        out/isa-f16c-test
    fi
fi
