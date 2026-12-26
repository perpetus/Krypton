#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Give files their old modification time when their content is still the same.

Ninja rebuilds whatever is older than its inputs. Every hosted stage prepares
the source again on a new machine, so all of it would look new. These tables
remember each file's content and time: a file that didn't change gets its old
time back, and one that did gets a time after every saved output.
"""

from concurrent.futures import ThreadPoolExecutor
import hashlib
import os
from pathlib import Path

_WORKERS = min(16, 2 * (os.cpu_count() or 4))


def _digest(path):
    with open(path, 'rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()[:32]


def tree_files(root, skip=('out', '.git')):
    """Regular files below root as relative POSIX paths; links are followed by
    whoever reads them, so only their targets matter."""
    pending = [('', os.fspath(root))]
    while pending:
        prefix, folder = pending.pop()
        with os.scandir(folder) as entries:
            for entry in entries:
                if entry.is_symlink():
                    continue
                if entry.is_dir():
                    if prefix or entry.name not in skip:
                        if entry.name != '__pycache__':
                            pending.append((f'{prefix}{entry.name}/', entry.path))
                elif entry.is_file():
                    yield prefix + entry.name


def _measure(path):
    """A missing or unreadable machine file simply isn't recorded."""
    try:
        return _digest(path), os.stat(path).st_mtime_ns
    except OSError:
        return None


def measure(paths, root=None):
    """{path: (digest, mtime_ns)} for paths, relative to root if it is given."""
    paths = list(paths)
    full = paths if root is None else [os.path.join(root, path) for path in paths]
    with ThreadPoolExecutor(_WORKERS) as pool:
        results = pool.map(_measure, full, chunksize=256)
        return {path: result for path, result in zip(paths, results) if result}


def write(table, path):
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open('w', encoding='utf-8', newline='\n') as stream:
        for name in sorted(table):
            digest, moment = table[name]
            stream.write(f'{moment}\t{digest}\t{name}\n')


def read(path):
    table = {}
    with path.open(encoding='utf-8', newline='\n') as stream:
        for line in stream:
            moment, digest, name = line.rstrip('\n').split('\t', 2)
            table[name] = (digest, int(moment))
    return table


def restore(current, saved, now, root=None):
    """Apply the saved times to unchanged files and now to changed ones.

    Updates current to match. Returns the names of changed or new files and of
    the files whose time could not be set.
    """
    changed, refused = [], []
    for name, (digest, moment) in current.items():
        old = saved.get(name)
        wanted = old[1] if old and old[0] == digest else now
        if wanted == now:
            changed.append(name)
        if wanted == moment:
            continue
        try:
            os.utime(name if root is None else Path(root, name), ns=(wanted, wanted))
        except OSError:
            refused.append(name)
            continue
        current[name] = (digest, wanted)
    return changed, refused
