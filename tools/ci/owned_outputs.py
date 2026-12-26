# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Name the objects compiled from files that Krypton owns or patches.

These are the files most likely to break on a new system, so a hosted build
compiles them first instead of reaching them after many hours.
"""

from concurrent.futures import ThreadPoolExecutor
import re
import subprocess

from targets import OUTPUT, layout

GRAPH = 'krypton_own.ninja'
TARGET = 'krypton_own_code'

_SOURCES = ('.c', '.cc', '.cpp', '.m', '.mm')
_BUILD = re.compile(rb'^build ([^:\s]+): \S*(?:cc|cxx|objc|objcxx) \.\./\.\./(\S+)', re.M)
_PATCHED = re.compile(r'^\+\+\+ b/(\S+)', re.M)


def owned_sources():
    own = {path.relative_to(layout.KRYPTON_CHROMIUM_SRC).as_posix()
           for path in layout.KRYPTON_CHROMIUM_SRC.rglob('*') if path.suffix in _SOURCES}
    for patch in layout.layer_patches('krypton'):
        own.update(name for name in _PATCHED.findall(patch.read_text(encoding='utf-8'))
                   if name.endswith(_SOURCES))
    return own


def _compiled(path):
    return _BUILD.findall(path.read_bytes())


def write_graph(ninja, targets):
    """Write a graph with one target for the owned objects that targets need."""
    own = owned_sources()
    with ThreadPoolExecutor(8) as pool:
        files = pool.map(_compiled, OUTPUT.joinpath('obj').rglob('*.ninja'), chunksize=64)
        objects = {output.decode() for found in files for output, source in found
                   if source.decode() in own}
    needed = set(subprocess.run([ninja, '-C', str(OUTPUT), '-t', 'inputs', *targets], check=True,
                                capture_output=True, text=True).stdout.splitlines())
    selected = sorted(objects & needed)
    if not selected:
        raise SystemExit('None of the owned files belong to this build; the graph has changed.')
    lines = ['include build.ninja', f'build {TARGET}: phony $']
    lines += [f'    {name} $' for name in selected[:-1]] + [f'    {selected[-1]}', '']
    (OUTPUT / GRAPH).write_text('\n'.join(lines), encoding='utf-8', newline='\n')
    return len(selected)
