#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-or-later
# licenses.sh <app folder>: puts the licence text of everything the Linux package holds in <app>/licenses.
# Stops when a library in <app>/lib has none. Run by build-kzsf-folder.sh in the build container.
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
app=$1
python=${PYTHON:-python3}
out=$app/licenses
mkdir -p "$out/libraries" "$out/source" "$out/python"
cp CREDITS.md "$app/"
cp LICENSE "$out/GPL-2.0.txt"

# Code built into the game.
for folder in gpu/third_party/* third_party/*; do
    for file in "$folder"/LICENSE* "$folder"/COPYRIGHT*; do
        [[ -f $file ]] && cp "$file" "$out/source/$(basename "$folder")-$(basename "${file%.txt}").txt"
    done
done
# Headers with their licence in the file itself (MIT, AMD).
sed -n '1,/\*\//p' gpu/third_party/gcn/include/gcn/si_ci_vi_merged_offset.h > "$out/source/gcn-LICENSE.txt"
sed -n '1,/^#pragma\|^#include/p' gpu/third_party/ffx-sdk/api/include/ffx_api.h > "$out/source/ffx-sdk-LICENSE.txt"

# The libraries: the copyright file of the system package each one came from.
missing=()
for lib in "$app"/lib/*.so*; do
    name=$(basename "$lib")
    if [[ $name == libSDL3.so* ]]; then
        for file in /usr/local/share/licenses/SDL3/LICENSE.txt /usr/share/licenses/SDL3/LICENSE.txt; do
            [[ -f $file ]] && { cp "$file" "$out/libraries/SDL3.txt"; continue 2; }
        done
    fi
    package=$(dpkg-query -S "*/$name" 2>/dev/null | grep -v '^diversion' | head -1 | cut -d: -f1 || true)
    text=/usr/share/doc/$package/copyright
    if [[ -n $package && -e $text ]]; then
        cp -L "$text" "$out/libraries/$package.txt"
        echo "$name  $package $(dpkg-query -W -f '${Version}' "$package" | head -1)"
    else
        missing+=("$name")
    fi
done > "$out/libraries/LIST.txt"
if (( ${#missing[@]} )); then
    echo "No licence text for: ${missing[*]}" >&2
    exit 1
fi
# The texts those files refer to (GPL, LGPL, Apache ...).
cp -rL /usr/share/common-licenses "$out/libraries/common-licenses"

# Python and what the launcher's folder holds of it.
"$python" - "$out/python" <<'PY'
import importlib.metadata as metadata
import sys
from pathlib import Path
out = Path(sys.argv[1])
for name in ('pillow', 'iced-x86', 'pyinstaller'):
    found = [f for f in metadata.files(name) or []
             if f.name.upper().startswith(('LICENSE', 'LICENCE', 'COPYING')) and f.suffix != '.py']
    if not found:
        fields = metadata.metadata(name)
        (out / f'{name}.txt').write_text(f"{name} {fields['Version']}: {fields.get('License') or ''} "
                                         f"{fields.get('License-Expression') or ''}\n{fields.get('Home-page') or ''}\n")
    for i, f in enumerate(found):
        (out / f"{name}{'-' + str(i) if i else ''}.txt").write_bytes(f.locate().read_bytes())
PY
for file in /usr/share/doc/python3*/copyright /usr/share/doc/libtcl*/copyright /usr/share/doc/libtk*/copyright; do
    [[ -e $file ]] && cp -L "$file" "$out/python/$(basename "$(dirname "$file")").txt"
done
# The texture pack tools.
for file in out/licenses-texpack/*; do [[ -f $file ]] && cp "$file" "$out/"; done
echo "Licences: $(find "$out" -type f | wc -l) files"
