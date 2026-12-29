# SPDX-License-Identifier: GPL-2.0-or-later
"""Build texture pack (launcher): an AI-upscaled pack made from the player's own game files.

1. Tools, downloaded once from their official releases and checked against pinned SHA-256 hashes:
   texconv (Microsoft DirectXTex, MIT) and realesrgan-ncnn-vulkan with its models (BSD-3-Clause).
2. bin/kz_texextract.exe reads the game's localcachepink lumps and streams and writes every texture's
   top level (dump format) to user/texpack-work/source.
3. tools/texpack/build_pack.py (run inside the launcher executable, --script) upscales them into
   user/texpack/<pack name>, the folder the game's Texture pack option lists.
Every step resumes where it stopped.

Linux (native build): texconv is built from DirectXTex's source with OWL and ships in bin/ (there is no
official Linux texconv to download). The models (and a fallback upscaler) come from the same official
Real-ESRGAN release as on Windows, its Ubuntu archive, pinned the same way (REALESRGAN_LINUX), downloaded
into the user folder when the port is read-only (the AppImage). The upscaler that runs is OWL's own build
in bin/ when it is there (tools/texpack/linux/fetch-build-realesrgan.sh): the same program on a 2026 ncnn
that uses the GPU's matrix units, 1.8x faster on an RX 9070 XT, with images within 50-78 dB PSNR of the
2022 release's (the 2022 release differs as much between two graphics cards). OWL's texconv does what texconv.exe does with the same DirectXTex
code: BC7 with DirectXTex's compute shader on the GPU (Vulkan instead of DirectCompute) and resize/mips
with Windows' WIC cubic arithmetic, so a pack built on Linux has the same bytes as one built on Windows
from the same upscaled images (checked 2026-12-26: whole files identical, RX 9070 XT on Linux vs RTX 4090
on Windows). The upscaler gives identical images with both builds on one GPU; between graphics cards
its half-precision maths differs slightly (about 99.5% of pixels within 1 of 255), as between two PCs.
"""
import functools
import hashlib
import http.client
import os
import re
import shutil
import subprocess
import sys
import urllib.request
import zipfile
from pathlib import Path

import kzsf_vram


def shown_path(*parts, sep=None):
    """A path inside the game folder as the player's system writes it (localcachepink\\lumps on Windows,
    localcachepink/lumps on Linux), for messages."""
    return (sep or os.sep).join(parts)


TEXCONV = ('https://github.com/microsoft/DirectXTex/releases/download/may2026/texconv.exe',
           'dcfdec10244e02cf5037fba089c55fb7e1326b1c8181742d77d15fa5cb5eef06')
REALESRGAN = ('https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/'
              'realesrgan-ncnn-vulkan-20220424-windows.zip',
              'abc02804e17982a3be33675e4d471e91ea374e65b70167abc09e31acb412802d')
# The same release's Linux build, pinned 2026-12-26 on BuserMachine (46,931,474 bytes, the release's
# asset size; GitHub publishes no digest for this 2022 release). None would make download_tools refuse.
REALESRGAN_LINUX = ('https://github.com/xinntao/Real-ESRGAN/releases/download/v0.2.5.0/'
                    'realesrgan-ncnn-vulkan-20220424-ubuntu.zip',
                    'e5aa6eb131234b87c0c51f82b89390f5e3e642b7b70f2b9bbe95b6a285a40c96')

PRESETS = ('quick', 'balanced', 'best')
EXTRACT_MARK = 'ok patches'
PACK_NAMES = {'quick': 'OWL AI pack - Quick', 'balanced': 'OWL AI pack - Balanced', 'best': 'OWL AI pack - Best'}
NO_WINDOW = getattr(subprocess, 'CREATE_NO_WINDOW', 0)


class Stopped(Exception):
    pass


def tools_dir(port_dir):
    return Path(port_dir) / 'tools'


def download_root(core):
    """Where the downloaded tools go: beside the port, or the user folder when the port cannot be
    written to (the Linux AppImage runs from a read-only mount)."""
    port = Path(core.PORT_DIR)
    return port if _windows() or os.access(port, os.W_OK) else Path(core.USER_DIR)


def _windows():
    return sys.platform == 'win32'


def _exe(name):
    return name + '.exe' if _windows() else name


def texconv_path(port_dir):
    if _windows():
        return tools_dir(port_dir) / 'texconv' / 'texconv.exe'
    return Path(port_dir) / 'bin' / 'texconv'   # built with OWL (DirectXTex source, MIT), not downloaded


def upscaler_path(port_dir, root=None):
    """The downloaded release's upscaler; its models folder is beside it."""
    return tools_dir(root or port_dir) / 'realesrgan' / _exe('realesrgan-ncnn-vulkan')


def run_upscaler_path(port_dir, root=None):
    """The upscaler a pack is built with: OWL's matrix-unit build in bin/ on Linux when it ships, else the
    downloaded release's."""
    own = Path(port_dir) / 'bin' / 'realesrgan-ncnn-vulkan'
    if not _windows() and own.exists():
        return own
    return upscaler_path(port_dir, root)


def extractor_path(port_dir):
    return Path(port_dir) / 'bin' / _exe('kz_texextract')


def _download(url, sha256, dest, progress, stop):
    dest.parent.mkdir(parents=True, exist_ok=True)
    part = dest.with_suffix(dest.suffix + '.part')
    digest = hashlib.sha256()
    try:
        with urllib.request.urlopen(url, timeout=60) as response, open(part, 'wb') as out:
            total = int(response.headers.get('Content-Length') or 0)
            done = 0
            while True:
                if stop.is_set():
                    raise Stopped()
                chunk = response.read(1 << 20)
                if not chunk:
                    break
                out.write(chunk)
                digest.update(chunk)
                done += len(chunk)
                progress(done, total)
    except http.client.HTTPException as error:  # a connection cut mid-file (IncompleteRead) is not an OSError
        raise OSError(f'{dest.name}: download interrupted ({type(error).__name__})') from error
    if digest.hexdigest() != sha256:
        part.unlink(missing_ok=True)
        raise OSError(f'{dest.name}: the download does not match the expected file')
    part.replace(dest)


def download_tools(port_dir, progress, stop, root=None):
    """progress(text_key, done, total). root: where downloads go (download_root), the port by default."""
    tools = tools_dir(root or port_dir)
    if not texconv_path(port_dir).exists():
        if not _windows():
            raise OSError(f'{texconv_path(port_dir)} is missing (it comes with OWL for Linux)')
        _download(*TEXCONV, texconv_path(port_dir), lambda d, t: progress('texpack_dl_texconv', d, t), stop)
    if not upscaler_path(port_dir, root).exists():
        source = REALESRGAN if _windows() else REALESRGAN_LINUX
        if not source[1]:
            raise OSError('the AI upscaler for Linux is not checked yet: texture packs cannot be built on Linux '
                          'with this version')
        archive = tools / 'realesrgan.zip'
        _download(*source, archive, lambda d, t: progress('texpack_dl_upscaler', d, t), stop)
        target = tools / 'realesrgan'
        shutil.rmtree(target, ignore_errors=True)
        target.mkdir(parents=True)
        with zipfile.ZipFile(archive) as z:
            for info in z.infolist():
                name = Path(info.filename)
                # Only plain relative paths: the archive's files land inside target.
                if info.is_dir() or name.is_absolute() or '..' in name.parts:
                    continue
                dest = target / name
                dest.parent.mkdir(parents=True, exist_ok=True)
                with z.open(info) as src, open(dest, 'wb') as out:
                    shutil.copyfileobj(src, out)
        # Some archives wrap everything in one folder: lift it.
        exe = next(target.rglob(upscaler_path(port_dir, root).name), None)
        if exe and exe.parent != target:
            for item in exe.parent.iterdir():
                shutil.move(str(item), str(target / item.name))
        archive.unlink(missing_ok=True)
        if not upscaler_path(port_dir, root).exists():
            raise OSError(f'{upscaler_path(port_dir, root).name} not found in the download')
        if not _windows():
            upscaler_path(port_dir, root).chmod(0o755)   # zipfile keeps no permissions


def _run(cmd, on_line, stop, cwd=None):
    process = subprocess.Popen(cmd, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True,
                               encoding='utf-8', errors='replace', creationflags=NO_WINDOW, cwd=cwd)
    try:
        for line in process.stdout:
            if stop.is_set():
                process.terminate()
                raise Stopped()
            on_line(line.rstrip())
    finally:
        process.wait()
    if stop.is_set():
        raise Stopped()
    if process.returncode:
        raise OSError(f'{Path(cmd[0]).name} stopped with code {process.returncode}')


def build(core, game_dir, preset, progress, stop):
    """progress(text_key, done, total, eta_seconds). Returns the pack folder name."""
    port = Path(core.PORT_DIR)
    work = Path(core.USER_DIR) / 'texpack-work'
    source = work / 'source'
    extractor = extractor_path(port)
    script = port / 'tools' / 'texpack' / 'build_pack.py'
    if not (Path(game_dir) / 'localcachepink' / 'lumps').is_dir():
        raise OSError(f"the game folder has no {shown_path('localcachepink', 'lumps')}")
    root = download_root(core)
    download_tools(port, lambda key, d, t: progress(key, d, t, None), stop, root)

    # The marker names what the extraction read. 'patches' (1.4): the update's .core.patch lumps too.
    # An older source folder ('ok') is extracted again; keys already there are skipped, so only the
    # textures the update changed are added.
    done_marker = source / 'complete'
    if not done_marker.exists() or done_marker.read_text(encoding='utf-8', errors='replace') != EXTRACT_MARK:
        pattern = re.compile(r'progress (\d+)/(\d+) files')

        def extract_line(line):
            m = pattern.match(line)
            if m:
                progress('texpack_extracting', int(m.group(1)), int(m.group(2)), None)
        args = [str(extractor), str(game_dir), str(source)]
        if preset != 'best':
            args.append('--colour-only')
        _run(args, extract_line, stop)
        done_marker.write_text(EXTRACT_MARK, encoding='utf-8')

    pack = Path(core.USER_DIR) / 'texpack' / PACK_NAMES[preset]
    pattern = re.compile(r'progress (\d+)/(\d+) eta (\d+)')

    def build_line(line):
        m = pattern.match(line)
        if m:
            progress('texpack_building', int(m.group(1)), int(m.group(2)), int(m.group(3)))
    run = core.run_command()[:1] + ['--script'] if core.FROZEN else [core.sys.executable, '-I']
    _run(run + [str(script), str(source), str(pack), '--texconv', str(texconv_path(port)),
                '--upscaler', str(run_upscaler_path(port, root)),
                '--models', str(upscaler_path(port, root).parent / 'models'), '--preset', preset], build_line, stop)
    return pack.name


# Whole-pack build times in minutes, measured on these cards (60-texture runs scaled to the whole pack,
# owl-tools/linux/AI-TEXTURES-LINUX-PLAN.md, 2026-12-26). Only measured cards get an estimate: the time
# left shows for every card once building starts. 'own': OWL's upscaler build (bin/, Linux), else the 2022
# release. The RX 9070 XT's 2022-release figures stand for Windows too (same program and card; the
# operating system changed nothing in the Proton check).
MEASURED_MINUTES = (
    # (name part, platform or None for both, own upscaler, {preset: minutes})
    ('RTX 4090', 'win32', False, {'quick': 5, 'balanced': 205, 'best': 225}),
    ('RX 9070 XT', 'linux', True, {'quick': 7, 'balanced': 245, 'best': 280}),
    ('RX 9070 XT', None, False, {'quick': 9, 'balanced': 350, 'best': 385}),
)


@functools.lru_cache(maxsize=1)
def _card_name():
    core = sys.modules.get('kzsf_launcher')
    try:
        return str(core.graphics_card()[0]) if core else ''
    except (OSError, ValueError, TypeError, IndexError):
        return ''


def estimate_minutes(preset, port_dir, card=None):
    """Measured minutes for a whole pack on this graphics card, None for a card not measured."""
    card = _card_name() if card is None else card
    own = run_upscaler_path(port_dir) != upscaler_path(port_dir)
    platform = 'win32' if _windows() else 'linux'
    for part, where, own_build, minutes in MEASURED_MINUTES:
        if part in card and where in (None, platform) and own_build == own:
            return minutes.get(preset)
    return None


def pack_index(core, name):
    """The game's texture_pack value for a pack folder (1-based, folders with index.txt, sorted)."""
    root = Path(core.USER_DIR) / 'texpack'
    names = sorted(p.name for p in root.iterdir() if (p / 'index.txt').exists()) if root.is_dir() else []
    return names.index(name) + 1 if name in names else 0


@functools.lru_cache(maxsize=1)
def suggested_preset():
    """Best for 12 GB of video memory or more, Balanced from 8 GB, Quick below (or unknown)."""
    try:
        out = subprocess.run(['nvidia-smi', '--query-gpu=memory.total', '--format=csv,noheader,nounits'],
                             capture_output=True, text=True, timeout=5, creationflags=NO_WINDOW).stdout
        mb = max(int(x) for x in out.split())
    except (OSError, ValueError, subprocess.SubprocessError):
        mb = _vram_from_registry() if sys.platform == 'win32' else _vram_from_vulkan()
    if mb >= 12000:
        return 'best'
    if mb >= 7500:
        return 'balanced'
    return 'quick' if mb else 'balanced'


def _vram_from_vulkan():
    """Linux and the Steam Deck (no registry): the card's memory from the launcher's Vulkan probe
    (kzsf_launcher.graphics_card), 0 when the launcher is not loaded or found no card."""
    core = sys.modules.get('kzsf_launcher')
    try:
        return int(core.graphics_card()[1]) if core else 0
    except (OSError, ValueError, TypeError, IndexError):
        return 0


def _vram_from_registry():
    try:
        import winreg
        key = r'SYSTEM\ControlSet001\Control\Class\{4d36e968-e325-11ce-bfc1-08002be10318}'
        best = 0
        with winreg.OpenKey(winreg.HKEY_LOCAL_MACHINE, key) as root:
            for i in range(32):
                try:
                    with winreg.OpenKey(root, f'{i:04d}') as sub:
                        value, _ = winreg.QueryValueEx(sub, 'HardwareInformation.qwMemorySize')
                        best = max(best, kzsf_vram.registry_mb(value))
                except OSError:
                    continue
        return best
    except OSError:
        return 0
