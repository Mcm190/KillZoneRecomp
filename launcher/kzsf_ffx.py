"""FSR 4.1.2 through AMD's FSR SDK 2.4 (backlog B27; the game side is gpu vk_fsr41_sdk.cpp).

AMD's two signed Vulkan DLLs are not in git or in the release zip: the launcher downloads them, unmodified,
from AMD's FidelityFX-SDK repository at the v2.4.0 tag (pinned to its commit) into ffx_sdk next to the port,
checks each file's SHA-256 and keeps AMD's licence text (Kits/FidelityFX/docs/license.md of the same tag)
beside them. The game loads them from GOW3_FFX_DIR. OWL never changes or inspects the DLLs.

UNTESTED ON HARDWARE: written without an AMD card. Off by default (res_method 'fsr412'); when the files are
missing or damaged the game keeps today's path (FSR 4 v07, else FSR 3.1).
"""
from pathlib import Path
import hashlib
import http.client
import urllib.request

TAG = 'v2.4.0'
COMMIT = '7539ae8b6568ad29ed78a753404351daf3b5cca7'  # GPUOpen-LibrariesAndSDKs/FidelityFX-SDK tag v2.4.0
BASE = f'https://raw.githubusercontent.com/GPUOpen-LibrariesAndSDKs/FidelityFX-SDK/{COMMIT}/'
LICENSE_NAME = 'LICENSE-AMD-FidelityFX-SDK.md'
# (name in the folder, path in AMD's repository, SHA-256, size in bytes). The DLLs: Authenticode signed by
# Advanced Micro Devices; loader 1.0.2.4555, upscaler 4.1.2.4555 (owl-tools/research/FSR-4-1-2-CHECK.md).
FILES = (
    ('amd_fidelityfx_loader_vk.dll', 'Kits/FidelityFX/signedbin/amd_fidelityfx_loader_vk.dll',
     '38a56a01fb3565c0757d9f5c1e4e69de4b65e5f2e5769b323b200dc1f142bab9', 39184),
    ('amd_fidelityfx_upscaler_vk.dll', 'Kits/FidelityFX/signedbin/amd_fidelityfx_upscaler_vk.dll',
     '4a7e895af6e0b615d40a84d59eb8c2b1054ad91cdd0c739567940270d51bdab7', 36135696),
    (LICENSE_NAME, 'Kits/FidelityFX/docs/license.md',
     '32357259b965d6a8001e9e508ba60eda6034027c5923a7d226ffbaff813c2bfb', 65770),
)
TOTAL_MB = round(sum(size for *_, size in FILES) / 1e6)

_checked = {}  # path -> (size, mtime_ns, sha256): status() runs on every page draw


def folder(port_dir):
    return Path(port_dir) / 'ffx_sdk'


def sha256(path):
    digest = hashlib.sha256()
    with open(path, 'rb') as f:
        while chunk := f.read(1 << 20):
            digest.update(chunk)
    return digest.hexdigest()


def _hash_cached(path):
    st = path.stat()
    key = (st.st_size, st.st_mtime_ns)
    known = _checked.get(str(path))
    if known and known[:2] == key:
        return known[2]
    value = sha256(path)
    _checked[str(path)] = key + (value,)
    return value


def status(where):
    """{'ok': every file present and matching, 'missing': [names], 'bad': [names with a wrong size or hash]}."""
    where = Path(where)
    missing, bad = [], []
    for name, _, digest, size in FILES:
        path = where / name
        if not path.is_file():
            missing.append(name)
        elif path.stat().st_size != size or _hash_cached(path) != digest:
            bad.append(name)
    return {'ok': not missing and not bad, 'missing': missing, 'bad': bad}


def download(where, progress=None, opener=urllib.request.urlopen):
    """Fetches the missing or damaged files and checks each one; progress(done, total) after each.
    Raises OSError on a failed download or a file that does not match its pinned SHA-256 (nothing is kept)."""
    where = Path(where)
    where.mkdir(parents=True, exist_ok=True)
    state = status(where)
    todo = [entry for entry in FILES if entry[0] in state['missing'] + state['bad']]
    for done, (name, path, digest, size) in enumerate(todo, 1):
        part = where / (name + '.part')
        request = urllib.request.Request(BASE + path, headers={'User-Agent': 'kzsf-launcher'})
        hasher = hashlib.sha256()
        try:
            with opener(request, timeout=120) as response, open(part, 'wb') as out:
                while chunk := response.read(1 << 16):
                    out.write(chunk)
                    hasher.update(chunk)
        except http.client.HTTPException as error:  # a connection cut mid-file is not an OSError
            part.unlink(missing_ok=True)
            raise OSError(f'{name}: download interrupted ({type(error).__name__})') from error
        except OSError:
            part.unlink(missing_ok=True)
            raise
        if part.stat().st_size != size or hasher.hexdigest() != digest:
            part.unlink(missing_ok=True)
            raise OSError(f'{name}: the file does not match AMD\'s v2.4.0 release (SHA-256 check failed)')
        part.replace(where / name)
        if progress:
            progress(done, len(todo))
    return len(todo)


def game_env(where):
    """The game reads AMD's DLLs from here (gpu ffx_sdk_loader.cpp)."""
    return {'GOW3_FFX_DIR': str(Path(where))}
