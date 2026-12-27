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

# Issue #29, round 3: what each switch must put into the menu's edge-alpha shader, and keep out.
dis=$(command -v spirv-dis || echo /c/msys64/clang64/bin/spirv-dis)
count() { "$dis" "$dump/$1" | grep -c "$2" || true; }
expect() { # module, pattern, count
    local got
    got=$(count "$1" "$2")
    if [[ $got != "$3" ]]; then
        echo "$1: $got x $2, expected $3"
        failed=$((failed + 1))
    fi
}
# No switch: the subgroup operation, three broadcasts, plain FMin / FMax.
expect edge-subgroup.spv OpGroupNonUniformQuadBroadcast 3
expect edge-subgroup.spv OpDPdxFine 0
expect edge-subgroup.spv "OpCapability GroupNonUniformQuad" 1
expect edge-subgroup.spv OpIsNan 0
# Quad broadcasts from derivatives: no subgroup operation or capability left.
expect edge-quad-derivative.spv OpGroupNonUniform 0
expect edge-quad-derivative.spv OpDPdxFine 3
expect edge-quad-derivative.spv OpDPdyFine 3
expect edge-quad-derivative.spv "OpCapability DerivativeControl" 1
# The test switch: neither.
expect edge-quad-self.spv OpGroupNonUniform 0
expect edge-quad-self.spv OpDPdxFine 0
# min / max: two selects each in both modes, on the bits (no OpIsNan a driver may fold away).
expect edge-nan-minmax.spv OpIsNan 0
# Two min / max with the rule (2 selects each) and the median (two more min steps and its own).
expect edge-nan-minmax.spv "OpSelect %f32_id" 9
expect edge-minmax-nan-test.spv "OpSelect %f32_id" 3
# A fix with the test switch that stands for the failure: the fix's code, not the failure's.
expect edge-quad-self-fixed.spv OpGroupNonUniform 0
expect edge-quad-self-fixed.spv OpDPdxFine 3
expect edge-quad-self-fixed.spv "OpCapability DerivativeControl" 1
expect edge-minmax-nan-fixed.spv "OpSelect %f32_id" 9
expect edge-minmax-nan-fixed.spv OpIsNan 0
expect edge-all-guard.spv OpGroupNonUniform 0
expect edge-all-mark.spv OpGroupNonUniform 0
echo "round 3 operation checks: $failed failed"
[[ $failed == 0 ]]
