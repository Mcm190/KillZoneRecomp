#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Intel compatibility (issue #14): builds and runs intel-compat-test and intel-spirv-test, then
# validates every module the second one writes with spirv-val, as a Vulkan 1.3 driver sees it.
#   bash tests/check_intel_spirv.sh [build dir, default out/gpu]
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
build=${1:-out/gpu}
case $(uname -s) in MINGW*|MSYS*) source ./msys2-env.sh ;; esac
ninja -C "$build" intel-compat-test intel-spirv-test >/dev/null
"$build/intel-compat-test"
dump=$(mktemp -d)
trap 'rm -rf "$dump"' EXIT
"$build/intel-spirv-test" "$dump"
val=$(command -v spirv-val || echo /c/msys64/clang64/bin/spirv-val)
failed=0
for module in "$dump"/*.spv; do
    if ! "$val" --target-env vulkan1.3 "$module"; then
        echo "spirv-val failed: $(basename "$module")"
        failed=$((failed + 1))
    fi
done
echo "spirv-val: $(ls "$dump"/*.spv | wc -l) modules, $failed failed"
[[ $failed == 0 ]]
