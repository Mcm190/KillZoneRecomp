#!/usr/bin/env bash
# Windows (MSYS2 CLANG64): builds every *-test target of out/gpu and runs it. `bash build.sh --test`
# calls this after the normal build; it can also run on its own once out/gpu is configured.
# http-test and rudp-test need a local peer on 127.0.0.1:17800 / 17801. They run through
# tests/run_http_test.py and tests/run_rudp_test.py, which start that peer. Run bare, they print
# SKIPPED and exit 77. Exit 77 counts as skipped here. The run fails when any test fails or does not build.
set -u
cd -- "$(dirname -- "$0")/.."
# shellcheck source=../msys2-env.sh
source ./msys2-env.sh
build=${GOW3_TEST_BUILD:-out/gpu}
# Windows programs find their temp folder through TMP/TEMP (GetTempPath, tmpfile). MSYS2 programs
# started from another MSYS runtime (Git Bash running build.sh, which puts C:/msys64/usr/bin first,
# so `bash` and `timeout` are MSYS2's) pass them on as POSIX /tmp or not at all. Then services,
# pad-learn, pad-record, isa-stub, np-probe, pipeline-binary-cache and thread-times fail. Give
# them the Windows form.
TMP=$(cygpath -w "${TMPDIR:-/tmp}") TEMP=$(cygpath -w "${TMPDIR:-/tmp}")
export TMP TEMP
python=${PYTHON:-}
if [[ -z $python ]]; then
    for candidate in python python3 py; do
        if command -v "$candidate" >/dev/null; then python=$candidate; break; fi
    done
fi
mapfile -t targets < <(ninja -C "$build" -t targets all | cut -d: -f1 | grep -E '^[a-z0-9-]+-test$' | sort -u)
echo "Building ${#targets[@]} test targets"
ninja -C "$build" -k 0 "${targets[@]}" > out/test-build.log 2>&1 || true
passed=() failed=() skipped=()
for target in "${targets[@]}"; do
    exe=$build/$target.exe
    if [[ ! -f $exe ]]; then failed+=("$target (not built, see out/test-build.log)"); continue; fi
    command=("$exe")
    case $target in
        warmup-build-test) skipped+=("$target (needs the game folder)"); continue ;;
        mp3-test) command+=(tests/data/sine.mp3) ;;
        videodec-test) command+=(tests/data/tiny.h264) ;;
        isa-stub-test) command+=(tests/data/isa_fixture.bin) ;;
        http-test|rudp-test)
            if [[ -z $python ]]; then skipped+=("$target (no Python for its loopback peer)"); continue; fi
            command=("$python" "tests/run_${target%-test}_test.py" "$exe") ;;
    esac
    # A watchdog instead of timeout(1), which has the same TMP/TEMP problem as above.
    "${command[@]}" > "out/$target.log" 2>&1 &
    pid=$!
    { sleep 300; kill "$pid" 2>/dev/null; } &
    watchdog=$!
    wait "$pid"
    status=$?
    kill "$watchdog" 2>/dev/null
    wait "$watchdog" 2>/dev/null
    case $status in
        0) passed+=("$target") ;;
        77) skipped+=("$target ($(grep -m1 SKIPPED "out/$target.log" || echo 'skipped'))") ;;
        *) failed+=("$target (exit $status, out/$target.log)") ;;
    esac
done
echo "Passed: ${#passed[@]}, skipped: ${#skipped[@]}, failed: ${#failed[@]}"
for line in "${skipped[@]}"; do echo "  skipped: $line"; done
for line in "${failed[@]}"; do echo "  FAILED: $line"; done
[[ ${#failed[@]} -eq 0 ]]
