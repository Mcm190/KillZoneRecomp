#!/usr/bin/env bash
# OWL 1.4 (B25, B62): the default-picture A/B of the post-process shader, off screen: builds
# post-process-pixels-test and runs it against post_process.frag as it was at BASE (default
# owl-1.4), compiled here. Run from the repository in MSYS2 CLANG64 after build.sh.
set -euo pipefail
base=${1:-owl-1.4}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git show "$base:gpu/shadps4/video_core/host_shaders/post_process.frag" > "$work/old.frag"
glslangValidator --target-env vulkan1.3 -S frag -o "$work/old.spv" "$work/old.frag" > /dev/null
ninja -C out/gpu post-process-pixels-test > /dev/null
out/gpu/post-process-pixels-test.exe "$work/old.spv"
