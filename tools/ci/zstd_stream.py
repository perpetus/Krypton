# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Write and read a zstd file through the zstd command, using every processor.

Python's own zstd module isn't part of every hosted Python; the command is on
every runner image.
"""

from contextlib import contextmanager
import subprocess


def _finish(process, stream):
    try:
        stream.close()
    finally:
        code = process.wait()
    if code:
        raise SystemExit(f'zstd ended with code {code}')


@contextmanager
def writer(path):
    with path.open('wb') as raw, \
            subprocess.Popen(['zstd', '-3', '-T0', '-q', '-c'], stdin=subprocess.PIPE,
                             stdout=raw) as process:
        yield process.stdin
        _finish(process, process.stdin)


@contextmanager
def reader(path):
    with subprocess.Popen(['zstd', '-d', '-q', '-c', str(path)],
                          stdout=subprocess.PIPE) as process:
        yield process.stdout
        # A reader that stops at the end marker leaves padding behind.
        while process.stdout.read(1024 * 1024):
            pass
        _finish(process, process.stdout)
