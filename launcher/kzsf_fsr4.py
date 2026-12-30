"""FSR 4 shader files (v07 INT8 model): the same set and commit as tools/fetch_fsr4_assets.sh.

Built by FireBurn/Q2RTX from AMD's MIT-licensed FidelityFX SDK source. Since OWL 1.4.1 every package ships
them in fsr4_shaders next to the port, where the game reads them (GOW3_FSR4_DIR, gpu vk_fsr4.cpp; the
SHA-256 of each is in tools/fsr4_assets.sha256, tools/fsr4_package.sh). Before, only the optimized passes
shipped and this download was the only way to the rest, so a game started without the launcher had no
FSR 4. The launcher's Download button now finds them installed; it fetches a file that was deleted.
"""
from pathlib import Path
import http.client
import urllib.request

COMMIT = 'ae8d628fae208813172446d1e49ed94150b04658'
BASE = f'https://raw.githubusercontent.com/FireBurn/Q2RTX/{COMMIT}/baseq2/fsr4_shaders/'
MODELS = ('native', 'quality', 'balanced', 'performance', 'ultraperf', 'drs')
TIERS = ('1080', '2160')


def files():
    names = ['LICENSE-FSR4-v07.txt', 'rcas.spv', 'spd_auto_exposure.spv']
    for model in MODELS:
        prefix = f'fsr4_model_v07_i8_{model}'
        names += [f'{prefix}_initializers.bin', f'{prefix}_pre_weights.bin', f'{prefix}_shader_manifest.json']
        for tier in TIERS:
            names += [f'{prefix}_{tier}_pre.spv', f'{prefix}_{tier}_post.spv']
            names += [f'{prefix}_{tier}_pass{p}.spv' for p in range(1, 13)]
    return names


def missing(folder: Path):
    return [name for name in files() if not (folder / name).is_file() or (folder / name).stat().st_size == 0]


def download(folder: Path, progress=None):
    """Fetches the missing files; progress(done, total) after each. Raises OSError on failure."""
    folder.mkdir(parents=True, exist_ok=True)
    todo = missing(folder)
    for done, name in enumerate(todo, 1):
        part = folder / (name + '.part')
        request = urllib.request.Request(BASE + name, headers={'User-Agent': 'kzsf-launcher'})
        try:
            with urllib.request.urlopen(request, timeout=60) as response, open(part, 'wb') as out:
                while chunk := response.read(1 << 16):
                    out.write(chunk)
        except http.client.HTTPException as error:  # a connection cut mid-file (IncompleteRead) is not an OSError
            raise OSError(f'{name}: download interrupted ({type(error).__name__})') from error
        part.replace(folder / name)
        if progress:
            progress(done, len(todo))
    return len(todo)
