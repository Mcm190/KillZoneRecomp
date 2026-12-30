#!/usr/bin/env bash
# Release checklist, run after package_kzsf.sh: version strings, the zip's contents, its SHA-256
# and VirusTotal link, and the state of git. Prints PASS / WARN / FAIL lines and exits 1 on any FAIL.
# It only reads: nothing is uploaded, tagged or pushed (those commands are printed for you).
# Run from an MSYS2 CLANG64 shell: bash packaging/windows/release_check.sh
# DIST_DIR=<folder> reads the zips from another checkout (default: dist/).
set -euo pipefail
cd -- "$(dirname -- "$0")/../.."
source ./msys2-env.sh

python=$(command -v python || command -v python3) || { echo 'Need Python 3 (mingw-w64-clang-x86_64-python)' >&2; exit 1; }
version=$(sed -n "s/^OWL_VERSION = '\(.*\)'.*/\1/p" launcher/kzsf_launcher.py | tr -d '\r')
[[ -n $version ]] || { echo 'No OWL_VERSION in launcher/kzsf_launcher.py' >&2; exit 1; }
version_re=${version//./\\.}
dist=${DIST_DIR:-dist}
zip="$dist/KillzoneShadowFall-OWL-$version-windows.zip"
notes="docs/release-notes/OWL-$version.md"

fails=0
warns=0
pass() { echo "PASS  $*"; }
warn() { echo "WARN  $*"; warns=$((warns + 1)); }
fail() { echo "FAIL  $*"; fails=$((fails + 1)); }

echo "Release check: OWL $version"
echo
echo '== Version'
pass "launcher/kzsf_launcher.py: OWL_VERSION = $version"
first=$(head -n 1 packaging/windows/LEEME-README.txt | tr -d '\r')
if [[ $first =~ OWL\ $version_re([^0-9.]|$) ]]; then
    pass 'LEEME-README.txt: first line matches'
else
    fail "LEEME-README.txt: first line is \"$first\""
fi
if grep -qE "^## OWL $version_re([[:space:]]|$)" CHANGELOG-OWL.md; then
    pass "CHANGELOG-OWL.md: has \"## OWL $version\""
else
    fail "CHANGELOG-OWL.md: no \"## OWL $version\" entry"
fi
if [[ -f $notes ]]; then
    pass "$notes exists"
else
    fail "$notes is missing (start from docs/release-notes/TEMPLATE.md)"
fi

echo
echo '== Zip'
sha=
if [[ ! -f $zip ]]; then
    fail "$zip is missing (run packaging/windows/package_kzsf.sh, or set DIST_DIR)"
else
    # The zip's listing and contents (MSYS2 has no unzip by default): one "LEVEL<tab>message" per
    # result, and indented detail lines.
    report=$("$python" -I - "$zip" "$dist" "$version" <<'PY'
import gzip, hashlib, re, sys, zipfile
from pathlib import Path

zip_path, dist, version = Path(sys.argv[1]), Path(sys.argv[2]), sys.argv[3]
# .prx files of OWL's own that may ship (paths inside the package folder). None today.
OWN_PRX = set()
# Entry count difference from the previous release that is worth a look.
MAX_DIFFERENCE = 20
SHOWN = 40


def say(level, message, details=()):
    print(f'{level}\t{message}')
    for line in details[:SHOWN]:
        print(f'INFO\t      {line}')
    if len(details) > SHOWN:
        print(f'INFO\t      ... and {len(details) - SHOWN} more')


def key(text):
    return tuple(int(part) for part in text.split('.'))


def names_of(path):
    with zipfile.ZipFile(path) as z:
        return [n for n in z.namelist() if not n.endswith('/')]


names = names_of(zip_path)
say('PASS', f'{zip_path.name}: {len(names)} files, {zip_path.stat().st_size:,} bytes')

older = []
for other in dist.glob('KillzoneShadowFall-OWL-*-windows.zip'):
    match = re.fullmatch(r'KillzoneShadowFall-OWL-([0-9]+(?:\.[0-9]+)*)-windows\.zip', other.name)
    if match and key(match[1]) < key(version):
        older.append((key(match[1]), match[1], other))
if not older:
    say('WARN', f'no earlier release zip in {dist}: file list not compared')
else:
    _, previous, path = max(older)
    before = set(names_of(path))
    added = sorted(set(names) - before)
    removed = sorted(before - set(names))
    difference = len(names) - len(before)
    changes = [f'+ {n}' for n in added] + [f'- {n}' for n in removed]
    level = 'WARN' if max(abs(difference), len(added), len(removed)) > MAX_DIFFERENCE else 'PASS'
    say(level, f'against {previous} ({len(before)} files): {difference:+d} files, '
               f'{len(added)} added, {len(removed)} removed', changes)

game, personal, secrets, trophy_keys = [], [], [], []
key_block = re.compile(rb'-----BEGIN [A-Z ]*PRIVATE KEY-----\r?\n[A-Za-z0-9+/=]{20}')
token = re.compile(rb'\b(ghp_[A-Za-z0-9]{36}|github_pat_[A-Za-z0-9_]{60,}|sk-[A-Za-z0-9_-]{40,})')
with zipfile.ZipFile(zip_path) as z:
    for name in names:
        inside = name.partition('/')[2]
        parts = inside.lower().split('/')
        folders, base = parts[:-1], parts[-1]
        if (base in ('eboot.bin', 'param.sfo') or re.search(r'\.(core|sprx|pkg|self)$', base)
                or (base.endswith('.prx') and inside not in OWN_PRX)
                or {'sce_sys', 'sce_module'} & set(folders)
                or (base.endswith('.spv') and not inside.startswith('fsr4_shaders/'))):
            game.append(name)
        if ({'user', 'savedata', 'cache'} & set(folders) or base == 'launcher.json'
                or re.search(r'\.(log|ini|sav|dmp)$', base)):
            personal.append(name)
        # The player's own trophy key (user/ps4/trophy/key.txt) and the cached Communication ID next to it.
        if base in ('key.txt', 'commid.txt', 'trophykey.txt') or 'trophy' in folders:
            trophy_keys.append(name)
        if (base == '.env' or base.startswith('.env.') or base.startswith('id_rsa') or base.startswith('id_ed25519')
                or re.search(r'\.(env|pem|key|pfx|p12|ppk)$', base)):
            secrets.append(name)
        elif z.getinfo(name).file_size < 2_000_000:
            data = z.read(name)
            if key_block.search(data) or token.search(data):
                secrets.append(f'{name} (private key or token inside)')

for found, good, bad in (
        (game, 'no game files (eboot.bin, sce_sys, sce_module, .core, .prx, .pkg)', 'game files'),
        (personal, 'no user data (user/, saves, settings, logs)', 'user data'),
        (secrets, 'no .env or keys', '.env, keys or tokens'),
        (trophy_keys, 'no trophy key file (key.txt, commid.txt, a trophy folder)', 'a trophy key file')):
    if found:
        say('FAIL', f'the zip holds {bad}:', found)
    else:
        say('PASS', good)

# The shader warm-up's files: there, and holding only the line types that carry no game code.
with zipfile.ZipFile(zip_path) as z:
    for wanted, tags, unpack in (('warmup/variants.list.gz', {b'H', b'V', b'P'}, gzip.decompress),
                                 ('warmup/ship-locations.tsv', {b'F', b'S'}, bytes)):
        found = [n for n in names if n.partition('/')[2] == wanted]
        if not found:
            say('FAIL', f'the zip has no {wanted}')
            continue
        other = {line.split(b' ')[0][:8] for line in unpack(z.read(found[0])).splitlines()} - tags
        if other:
            say('FAIL', f'{wanted} holds other lines than {b" ".join(sorted(tags)).decode()}')
        else:
            say('PASS', f'{wanted}: present')

# Intel XeSS: Intel's libxess.dll (XeSS SDK 3.0.2, unmodified) with Intel's licence and notices next to it.
XESS_SHA = '251659dd84a3e84de67c886a4186e01f3eca49b00641906fe38bb6b807e5d5b7'
inside = {n.partition('/')[2]: n for n in names}
missing = [w for w in ('bin/libxess.dll', 'licenses/LICENSE-XeSS.txt', 'licenses/XeSS-third-party-programs.txt')
           if w not in inside]
if missing:
    say('FAIL', 'Intel XeSS is not complete in the zip (XESS_CACHE for package_kzsf.sh):', missing)
else:
    import hashlib
    with zipfile.ZipFile(zip_path) as z:
        sha = hashlib.sha256(z.read(inside['bin/libxess.dll'])).hexdigest()
        licence = z.read(inside['licenses/LICENSE-XeSS.txt']).decode('utf-8', 'replace')
    if sha != XESS_SHA:
        say('FAIL', f'bin/libxess.dll is not Intel\'s XeSS SDK 3.0.2 file (SHA-256 {sha})')
    elif 'Intel Simplified Software License' not in licence:
        say('FAIL', 'licenses/LICENSE-XeSS.txt is not Intel\'s licence text')
    else:
        say('PASS', 'Intel XeSS: libxess.dll (SDK 3.0.2) with its licence and notices')

# FSR 4 (since 1.4.1): AMD's v07 model ships whole, each file the one tools/fsr4_assets.sha256 names, with the
# 24 passes of opt/ and its licence; before, a game started without the launcher (a Steam tile, --play) had none.
fsr4_list = [line.split() for line in Path('tools/fsr4_assets.sha256').read_text(encoding='utf-8').splitlines()
             if line.strip()]
fsr4_names = {f for _, f in fsr4_list}
with zipfile.ZipFile(zip_path) as z:
    wrong = [f for digest, f in fsr4_list if f'fsr4_shaders/{f}' not in inside
             or hashlib.sha256(z.read(inside[f'fsr4_shaders/{f}'])).hexdigest() != digest]
opt = [n for n in inside if n.startswith('fsr4_shaders/opt/') and n.endswith('.spv')]
extra = [n for n in inside if n.startswith('fsr4_shaders/') and not n.startswith('fsr4_shaders/opt/')
         and not n.endswith('/') and n[len('fsr4_shaders/'):] not in fsr4_names]
if wrong:
    say('FAIL', f'FSR 4: {len(wrong)} of the {len(fsr4_list)} files of tools/fsr4_assets.sha256 missing or different:',
        wrong)
elif extra or len(opt) != 24:
    say('FAIL', f'FSR 4: {len(opt)} passes in opt/ (24 expected), other files:', extra)
elif 'licenses/LICENSE-FSR4-v07.txt' not in inside:
    say('FAIL', 'FSR 4: licenses/LICENSE-FSR4-v07.txt is missing (third_party_notices.py)')
else:
    say('PASS', f'FSR 4: the {len(fsr4_list)} files of tools/fsr4_assets.sha256 and the 24 passes of opt/, '
                'with the licence')

readme = [n for n in names if n.partition('/')[2] == 'LEEME - README.txt']
with zipfile.ZipFile(zip_path) as z:
    first = z.read(readme[0]).decode('utf-8-sig', 'replace').split('\n')[0].strip() if readme else ''
if re.search(rf'OWL {re.escape(version)}(?![0-9.])', first):
    say('PASS', f'the zip\'s LEEME says {version}')
else:
    say('FAIL', f'the zip\'s LEEME does not say {version} (packaged before the version change?)')
PY
    ) || report="${report:-}"$'\nFAIL\tthe zip could not be read'
    while IFS=$'\t' read -r level message; do
        case $level in
            PASS) pass "$message" ;;
            WARN) warn "$message" ;;
            FAIL) fail "$message" ;;
            *) echo "$message" ;;
        esac
    done <<<"${report//$'\r'/}"
    # Third-party notices (third_party_notices.py): every program file of the zip has its entry in
    # licenses/THIRD-PARTY-NOTICES.md, and every licence text the list names is in the zip.
    if notices=$("$python" -I packaging/windows/third_party_notices.py --check-zip "$zip" 2>&1); then
        pass "${notices//$'\r'/}"
    else
        fail 'third-party notices: program files without an entry, or licence texts that are missing'
        printf '%s\n' "${notices//$'\r'/}" | sed 's/^/        /'
    fi
    # Release notes: while the zip holds NVIDIA's or Intel's upscaler libraries, the notes say what they are
    # (docs/release-notes/TEMPLATE.md, "Third-party files"). A missing notes file already failed above.
    upscaler_sentence='These upscaler libraries are separate third-party files under their own licences; you can delete them.'
    if "$python" -I -c 'import sys, zipfile
names = {n.rsplit("/", 1)[-1].lower() for n in zipfile.ZipFile(sys.argv[1]).namelist()}
sys.exit(0 if names & {"nvngx_dlss.dll", "nvngx_dlssg.dll", "libxess.dll"} else 1)' "$zip"; then
        if [[ ! -f $notes ]]; then
            :
        elif grep -qF "$upscaler_sentence" "$notes"; then
            pass 'release notes say the upscaler libraries are separate third-party files'
        else
            fail "$notes lacks the sentence: \"$upscaler_sentence\""
        fi
    fi
    sha=$(sha256sum "$zip" | awk '{print $1}' | tr -d '\\')
    echo
    echo "SHA-256  $sha"
fi

echo
echo '== VirusTotal (every release from 1.1 on links its scan in the notes)'
if [[ -z $sha ]]; then
    fail 'no zip, no SHA-256'
else
    url="https://www.virustotal.com/gui/file/$sha"
    echo "  $url"
    echo '  1. Open https://www.virustotal.com/gui/home/upload and choose the zip:'
    echo "     $zip"
    echo '  2. Wait for the scan, then open the link above (it works only after the upload).'
    echo "  3. Paste the link into $notes (and the GitHub release text), commit, run this again."
    echo '  Packaging again changes the zip and its SHA-256: upload and paste the new one.'
    if [[ -f $notes ]] && grep -qF "$url" "$notes"; then
        pass 'release notes link this zip'\''s scan'
    elif [[ -f $notes ]] && grep -qF 'virustotal.com/gui/file/' "$notes"; then
        fail 'release notes link another file'\''s scan (not this zip)'
    else
        warn "paste the VirusTotal link into $notes"
    fi
fi

echo
echo '== Git'
changes=$(git status --porcelain -- . ':(exclude)gpu/third_party/fsr-vulkan')
if [[ -z $changes ]]; then
    pass 'working tree clean (gpu/third_party/fsr-vulkan ignored)'
else
    fail 'uncommitted changes:'
    sed 's/^/        /' <<<"$changes"
fi
branch=$(git rev-parse --abbrev-ref HEAD)
# The release line: "owl" up to 1.3, "owl-<major>.<minor>" from 1.4 on (owl-1.4 for 1.4.x).
release_branch="owl-${version%.*}"
if [[ $branch == owl || $branch == "$release_branch" ]]; then
    pass "HEAD is on $branch"
else
    fail "HEAD is on $branch, not owl or $release_branch"
fi
tag="v$version"
if ! git rev-parse -q --verify "refs/tags/$tag" >/dev/null; then
    pass "tag $tag is not taken"
elif [[ $(git rev-parse "refs/tags/$tag^{commit}") == $(git rev-parse HEAD) ]]; then
    pass "tag $tag exists, on HEAD"
else
    warn "tag $tag exists on another commit than HEAD"
fi

echo
echo 'When everything passes, publish by hand (not run by this script):'
echo "  git tag $tag"
echo "  git push github $branch:main"
echo "  git push github $tag"
echo "  Then create the GitHub release for $tag: notes from $notes, attach $zip"

echo
echo "Result: $fails FAIL, $warns WARN"
((fails == 0))
