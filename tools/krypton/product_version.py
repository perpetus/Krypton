# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Krypton's Windows product version, independent of Chromium's engine version."""

import re
from pathlib import Path

from krypton import layout

_KEYS = ('KRYPTON_MAJOR', 'KRYPTON_MINOR', 'KRYPTON_PATCH', 'KRYPTON_PLATFORM')


def parts():
    """Use the same canonical release marker for compilation and packaging."""
    values = layout.KRYPTON_VERSION.read_text(encoding='utf-8').strip().split('.')
    if len(values) != 4 or any(not re.fullmatch(r'0|[1-9][0-9]*', value)
                               or int(value) > 65535 for value in values):
        raise ValueError('version.txt must contain a canonical four-part Windows version')
    return dict(zip(_KEYS, values))


def sync(source_tree: Path):
    """Sync the dedicated build input without rewriting an unchanged version."""
    values = parts()
    path = source_tree / 'chrome/KRYPTON_VERSION'
    data = ''.join(f'{name}={value}\n' for name, value in values.items())
    if path.is_file():
        current = path.read_text(encoding='utf-8')
        if current == data:
            return
        previous = dict(line.split('=', 1) for line in current.splitlines())
        if tuple(int(value) for value in values.values()) <= tuple(
                int(previous[name]) for name in _KEYS):
            raise ValueError('version.txt must increase the prepared Krypton version')
    path.write_text(data, encoding='utf-8', newline='\n')
