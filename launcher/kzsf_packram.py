# SPDX-License-Identifier: GPL-2.0-or-later
"""The Best texture pack on a PC with little system RAM (PC memory, not video memory).

Measured on one PC (RTX 4090, 32 GB RAM, Best pack, 4K; owl-tools/research/LEVELSTART-14.md 4.24): the game's
peak private memory with the pack is 19.8-20.8 GB in 1.4. Under BEST_MIN_RAM_GB of installed RAM the launcher
says so next to the pack choice and asks once more before it builds Best ("Use Best anyway"). Nothing is locked:
after the confirm Best builds and runs as before. The confirm is kept in launcher.json (best_low_ram_ok, the GB
it was given for) so game.log's settings line and the bug report's system.txt say it was chosen knowingly.

The RAM source is injectable (ram_mb=...) so the tests can try 8, 16, 24 and 32 GB on any machine.
"""
from pathlib import Path
import sys

BEST_MIN_RAM_GB = 24   # installed RAM below which Best gets the warning and the confirm
# Windows reports a little less than is installed (a 32 GB PC shows 31.8 GB), a PC with integrated graphics
# reserves some for it, and Linux's MemTotal leaves out the firmware's share. So the rule is: the warning shows when
# less than BEST_MIN_RAM_GB - REPORTED_SLACK_GB = 22 GB is reported, which means PCs with 16 GB or less (and 20 GB
# ones); 23.4, 23.6 and 31.8 GB reported get no warning, 15.7 GB reported warns as "This PC has 16 GB". The launcher
# note and Check my setup (kzsf_health.check_texpack_ram) both use low_ram and note, so they give the same N.
REPORTED_SLACK_GB = 2
SETTING = 'best_low_ram_ok'   # launcher.json: the RAM (GB) the player confirmed Best for; 0 = never

TEXTS = {
    'en': {
        'label': 'Warning:',
        'note': 'Best needs about 21 GB of memory at 4K (measured peak 20-21 GB). This PC has {gb} GB. The game may '
                'stutter, slow down or stop with an out-of-memory message. Balanced is recommended. (Best has not '
                'been tested with 16 GB of RAM or less.)',
        'confirm': 'Use Best anyway',
        'cancel': 'Cancel',
        'help': ' The launcher warns when Best is chosen on a PC with less than {min} GB of RAM.',
    },
    'es': {
        'label': 'Aviso:',
        'note': 'Máximo necesita unos 21 GB de memoria a 4K (pico medido de 20-21 GB). Este PC tiene {gb} GB. El '
                'juego puede dar tirones, ir más lento o cerrarse con un mensaje de falta de memoria. Se recomienda '
                'Equilibrado. (Máximo no se ha probado con 16 GB de RAM o menos.)',
        'confirm': 'Usar Máximo de todos modos',
        'cancel': 'Cancelar',
        'help': ' El launcher avisa cuando se elige Máximo en un PC con menos de {min} GB de RAM.',
    },
}


def tr(lang, key, **values):
    return (TEXTS.get(lang) or TEXTS['en'])[key].format(**values)


def _linux_online_blocks_mb(root='/sys/devices/system/memory'):
    """The installed RAM from the memory blocks that are online (block_size_bytes x memory*/state 'online'), in
    MiB, or None. Readable without root. MemTotal leaves out what the firmware and the kernel keep (768 MiB on a
    32 GB desktop, the Steam Deck's 1 GB video carve-out), so a 24 GB PC would read 23.4 GB there."""
    base = Path(root)
    try:
        size = int((base / 'block_size_bytes').read_text(encoding='ascii').strip(), 16)
        online = sum(1 for state in base.glob('memory*/state')
                     if state.read_text(encoding='ascii', errors='replace').strip() == 'online')
    except (OSError, ValueError):
        return None
    return (size * online) >> 20 if size > 0 and online else None


def _linux_total_mb(path='/proc/meminfo'):
    """MemTotal of /proc/meminfo in MiB, or None."""
    try:
        for line in Path(path).read_text(encoding='utf-8', errors='replace').splitlines():
            key, _, rest = line.partition(':')
            if key == 'MemTotal' and rest.split():
                return int(rest.split()[0]) >> 10   # kB
    except (OSError, ValueError):
        return None
    return None


def total_ram_mb(platform=None, meminfo='/proc/meminfo', sysfs='/sys/devices/system/memory'):
    """The installed RAM in MiB (Windows: GlobalMemoryStatusEx ullTotalPhys; Linux: the online memory blocks,
    else MemTotal), or None."""
    platform = platform or sys.platform
    if platform == 'win32':
        try:
            import guest_memory
            return guest_memory.physical_memory_mb()
        except Exception:  # noqa: BLE001  (no number: no note, the choice works as always)
            return None
    if platform.startswith('linux'):
        return _linux_online_blocks_mb(sysfs) or _linux_total_mb(meminfo)
    return None


def ram_gb(ram_mb):
    """Whole GB as a player reads them: a 16 GB PC reports about 15.8 GB, a 24 GB one about 23.8."""
    return round(ram_mb / 1024) if ram_mb else 0


def low_ram(preset, ram_mb):
    """The PC's RAM in GB (as shown) when the Best pack gets the warning there, else 0 (other presets, enough
    RAM, unknown). Decided on the reported MiB, not the rounded GB: 23.4 GB reported is a 24 GB PC (no warning),
    15.7 GB is a 16 GB PC (warning)."""
    if preset != 'best' or not ram_mb or ram_mb >= (BEST_MIN_RAM_GB - REPORTED_SLACK_GB) * 1024:
        return 0
    return max(1, ram_gb(ram_mb))


def note(lang, preset, ram_mb):
    """The warning shown next to the pack choice (and in the confirm), or '' when there is none. It starts with
    'Warning:' / 'Aviso:' so it does not rely on the red colour (web style .warning-text)."""
    gb = low_ram(preset, ram_mb)
    return f"{tr(lang, 'label')} {tr(lang, 'note', gb=gb)}" if gb else ''


def confirmed(settings, ram_mb):
    """Whether the player confirmed Best for this PC's RAM (a later RAM change asks again)."""
    try:
        value = int((settings or {}).get(SETTING, 0) or 0)
    except (TypeError, ValueError):
        return False
    return value > 0 and value == ram_gb(ram_mb)


def log_line(preset, ram_mb, settings):
    """The one line for game.log and the bug report while Best runs with too little RAM, else ''."""
    gb = low_ram(preset, ram_mb)
    if not gb:
        return ''
    how = ('the launcher warned; the player confirmed' if confirmed(settings, ram_mb)
           else 'no confirm recorded in the launcher')
    return f'Texture pack Best chosen with {gb} GB RAM ({how})'
