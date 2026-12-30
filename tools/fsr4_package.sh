#!/usr/bin/env bash
# tools/fsr4_package.sh <folder>: puts FSR 4 into a package folder (packaging/windows/package_kzsf.sh,
# packaging/linux/build-kzsf-folder.sh, packaging/deck/build.sh): AMD's MIT-licensed v07 model, the 189 files
# of tools/fsr4_assets.sha256 (30.6 MB, each checked), and the 24 fixed and faster passes built from it
# (tools/fsr4_optimize.sh, fsr4_shaders/opt). Since OWL 1.4.1 the whole set ships: before, only opt/ did and
# the launcher downloaded the rest at first use, so a game started without the launcher (a Steam tile,
# --play) had no FSR 4 and fell back to FSR 3.1 (BuserMachine, 2026-12-29). The launcher's Download button
# finds the files installed and stays the way to repair a deleted one (launcher/kzsf_fsr4.py).
# Fetches what this tree lacks (tools/fetch_fsr4_assets.sh; spirv-cross and glslangValidator build opt/).
set -euo pipefail
cd -- "$(dirname -- "$0")/.."
dest=${1:?usage: tools/fsr4_package.sh <package folder>}
list=tools/fsr4_assets.sha256
complete() {
    [[ $(find fsr4_shaders/opt -maxdepth 1 -name '*.spv' 2>/dev/null | wc -l) == 24 ]] &&
        (cd fsr4_shaders && sha256sum --quiet -c "../$list") >/dev/null 2>&1
}
complete || bash tools/fetch_fsr4_assets.sh
opt_count=$(find fsr4_shaders/opt -maxdepth 1 -name '*.spv' 2>/dev/null | wc -l)
if [[ $opt_count != 24 ]]; then
    echo "fsr4_shaders/opt holds $opt_count passes, 24 expected (spirv-cross and glslangValidator needed)" >&2
    exit 1
fi
(cd fsr4_shaders && sha256sum --quiet -c "../$list") ||
    { echo "fsr4_shaders: a file is missing or differs from $list" >&2; exit 1; }
mkdir -p "$dest/fsr4_shaders/opt"
cp fsr4_shaders/opt/*.spv "$dest/fsr4_shaders/opt/"
while read -r _ file; do cp "fsr4_shaders/$file" "$dest/fsr4_shaders/"; done < "$list"
# Exactly the listed files, and opt/.
listed=$(awk '{print $2}' "$list" | sort)
shipped=$(find "$dest/fsr4_shaders" -mindepth 1 -maxdepth 1 -type f -printf '%f\n' | sort)
if [[ $listed != "$shipped" ]]; then
    echo "$dest/fsr4_shaders: not exactly the files of $list:" >&2
    diff <(echo "$listed") <(echo "$shipped") >&2 || true
    exit 1
fi
echo "FSR 4: $(wc -l < "$list") model files and $opt_count optimized passes in $dest/fsr4_shaders"
