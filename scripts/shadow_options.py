#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Sun shadow quality for run.py (launcher Graphics "Shadow quality", settings.ini shadow_quality,
env GOW3_SHADOW_QUALITY; the game side is src/shadow_quality_hook.h).

standard keeps the game's 1536x1536 sun shadow maps (four targets in the game's table, three of them
sharing one alias: two images, measured in game 2026-12-24); high makes them 2048, ultra 3072, max 4096
(the top: 4096 is the image size Vulkan guarantees on every card). The maps are game render targets, so they come out of the game's GPU render target arena: a bigger
level also takes the smallest "Scene memory" patch that covers the extra, on top of what an
ultrawide scene already asks for (GOW3_SHADOW_POOL=0 leaves the arena as it is, for tests).
With little video memory the level stays standard: the game's Low VRAM mode (GOW3_LOW_VRAM_MODE on,
or a budget of 3 GB or less) and budgets up to 4 GB; up to 6 GB at most ultra (the game applies the
same limits, src/shadow_quality_hook.h gow3_shadow_quality_cap).
owl-tools/research/SHADOWS-1.4.md has the numbers and the test.
"""

LEVELS = ('standard', 'high', 'ultra', 'max')
SIDES = {'standard': 1536, 'high': 2048, 'ultra': 3072, 'max': 4096}
MAPS = 2                       # host images: four 1536 targets in the game's table, three share one alias
POOLS_MB = (256, 512, 768, 1024, 1280)  # the "Scene memory - N MB" patches (tools/make_kzsf_res_patches.py)
LOW_VRAM_MB = 3072             # gpu/.../vk_low_vram.h MaxBudgetMb
STANDARD_UP_TO_MB = 4096       # budgets up to 4 GB: standard
ULTRA_UP_TO_MB = 6144          # budgets up to 6 GB: at most ultra


def level(value):
    """standard / high / ultra / max from a setting's text (also 0..3 or the side); else standard."""
    text = str(value or '').strip().lower()
    for name, side in SIDES.items():
        if text in (name, str(LEVELS.index(name)), str(side)):
            return name
    return 'standard'


def maps_mib(name):
    """Video memory of the sun shadow maps (two D32 images, 4 bytes a texel) in MiB."""
    side = SIDES[level(name)]
    return side * side * 4 * MAPS // (1 << 20)


def extra_mib(name):
    """What a level adds over standard, MiB (high 14, ultra 54, max 110)."""
    return maps_mib(name) - maps_mib('standard')


def _switch(text):
    text = str(text or '').strip().lower()
    return 1 if text in ('1', 'on', 'true', 'yes') else 0 if text in ('0', 'off', 'false', 'no') else -1


def effective(name, budget_mb=None, low_vram_mode=None):
    """(level, reason) after the video memory limits; reason is '' when nothing was lowered.
    budget_mb: the player's video memory budget (GOW3_VRAM_BUDGET_MB, None = Auto); low_vram_mode:
    GOW3_LOW_VRAM_MODE."""
    name = level(name)
    if name == 'standard':
        return name, ''
    forced = _switch(low_vram_mode)
    try:
        budget = int(budget_mb) if budget_mb not in (None, '', 'auto') else 0
    except (TypeError, ValueError):
        budget = 0
    if forced == 1 or (forced != 0 and budget and budget <= LOW_VRAM_MB):
        return 'standard', 'Low VRAM mode'
    if budget and budget <= STANDARD_UP_TO_MB:
        return 'standard', f'video memory budget {budget} MB'
    if name == 'max' and budget and budget <= ULTRA_UP_TO_MB:
        return 'ultra', f'video memory budget {budget} MB'
    return name, ''


def memory_patch(scene_patch, name, pool=True):
    """The "Scene memory - N MB" patch for an ultrawide scene's own patch (None without one) plus the
    shadow maps of `name`: the smallest that covers both, None when nothing is needed."""
    need = int(scene_patch.split(' - ')[1].split()[0]) if scene_patch else 0
    extra = extra_mib(name) if pool else 0
    if not extra:
        return scene_patch
    return f'Scene memory - {next((mb for mb in POOLS_MB if need + extra <= mb), POOLS_MB[-1])} MB'


def from_environment(env, ini):
    """(requested level, effective level, reason) for this start: GOW3_SHADOW_QUALITY, else the
    settings file's shadow_quality."""
    requested = level(env.get('GOW3_SHADOW_QUALITY') or ini.get('shadow_quality', 'standard'))
    applied, reason = effective(requested, env.get('GOW3_VRAM_BUDGET_MB'), env.get('GOW3_LOW_VRAM_MODE'))
    return requested, applied, reason
