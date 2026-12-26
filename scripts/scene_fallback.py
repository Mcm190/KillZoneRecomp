# SPDX-License-Identifier: GPL-2.0-or-later
"""The upscaler fallback's note (issue #18): <user>/scene_fallback.json, written by the GPU side
(gpu/.../upscaler_fallback.h) when the last upscaler in the chain (FSR 4 -> FSR 3.1) could not be created for a
scene above 1080p, the sign that the card's video memory was full. The next start with the SAME scene size and
the SAME video memory budget draws the smaller size the note names (run.py); any other choice (a smaller
resolution, a quality mode, another budget) ignores it, and the launcher's "Try ... again" button deletes it.
Used by run.py and by the launcher's Check my setup (kzsf_health.check_scene_fallback). Standard library only."""
import json
from pathlib import Path

NAME = 'scene_fallback.json'


def _size(text):
    try:
        width, height = (int(v) for v in str(text).lower().split('x'))
    except ValueError:
        return None
    return (width, height) if width > 0 and height > 0 else None


def read(user_dir):
    """The note as {'from', 'scene', 'budget'} ('WxH', 'WxH', 'auto' or MB as text), or None (none, or broken)."""
    try:
        data = json.loads((Path(user_dir) / NAME).read_text(encoding='utf-8'))
        sizes = _size(data['from']), _size(data['scene'])
    except (OSError, ValueError, KeyError, TypeError):
        return None
    if None in sizes or sizes[1][0] * sizes[1][1] >= sizes[0][0] * sizes[0][1]:
        return None
    return {'from': '%dx%d' % sizes[0], 'scene': '%dx%d' % sizes[1], 'budget': str(data.get('budget') or 'auto')}


def applies(note, asked, budget):
    """Whether a start that asks for scene `asked` with this video memory budget ('auto' or MB) draws the
    note's smaller scene instead: only the choice that failed. An older note without a budget counts as 'auto'."""
    return bool(note) and _size(asked) is not None and '%dx%d' % _size(asked) == note['from'] and \
        str(budget or 'auto') == note['budget']


def clear(user_dir):
    """Deletes the note (the launcher's "Try again" button); True when there was one."""
    try:
        (Path(user_dir) / NAME).unlink()
    except FileNotFoundError:
        return False
    return True
