#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Builds dist/*.AppImage in an Ubuntu 24.04 container (podman or docker), so that it also starts on systems
# older than this one. The container has its own build folder (out/ubuntu-24.04); out/ is not touched.
#   packaging/linux/container.sh            everything
#   packaging/linux/container.sh <command>  a command in the container instead
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
engine=$(command -v podman || command -v docker) || { echo 'Need podman or docker' >&2; exit 1; }
image=localhost/kzsf-build:24.04-2
"$engine" image inspect "$image" >/dev/null 2>&1 || "$engine" build -t "$image" -f packaging/linux/Containerfile packaging/linux
mkdir -p out/ubuntu-24.04 dist
if (( $# == 0 )); then
    set -- bash -c 'GOW3_LTO=${GOW3_LTO:-ON} bash build.sh && bash tools/fsr41_build.sh && bash packaging/linux/build-appimage.sh'
fi
exec "$engine" run --rm --security-opt label=disable --init -v "$PWD:/src" -v "$PWD/out/ubuntu-24.04:/src/out" -w /src \
    -e PYTHON=/opt/venv/bin/python -e APPIMAGE_EXTRACT_AND_RUN=1 -e GOW3_LTO -e GOW3_PGO -e OWL_PACKAGE_LABEL "$image" "$@"
