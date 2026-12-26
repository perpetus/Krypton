# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""What a hosted build makes for each system and processor."""

from dataclasses import dataclass
import os
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from krypton import layout  # pylint: disable=wrong-import-position

SOURCE = layout.SOURCE_TREE
OUTPUT = SOURCE / 'out' / 'Default'
# Logs and tables of one stage; never part of the source tree.
WORK = layout.BUILD_DIR / 'ci'


@dataclass(frozen=True)
class Target:
    system: str
    cpu: str

    def __str__(self):
        return f'{self.system}-{self.cpu}'

    @property
    def build_targets(self):
        return {'linux': ('chrome', 'chrome_sandbox')}.get(self.system, ('chrome',))

    @property
    def ninja(self):
        """Windows takes its verified Ninja from PATH; the others use Chromium's."""
        return 'ninja' if self.system == 'windows' else str(SOURCE / 'third_party/ninja/ninja')

    @property
    def gn(self):
        return str(SOURCE / {'windows': 'buildtools/win/gn.exe', 'linux': 'buildtools/linux64/gn',
                             'macos': 'buildtools/mac/gn'}[self.system])


def parse(name):
    system, _, cpu = name.partition('-')
    if system not in ('windows', 'linux', 'macos') or cpu not in ('x64', 'arm64'):
        raise ValueError(f'Unknown target {name!r}; use for example linux-x64')
    return Target(system, cpu)


def progress_prefix(target):
    """Saved progress is only worth restoring for the same Chromium version."""
    return f'progress-{target}-{layout.chromium_version()}-'


def set_outputs(**values):
    """Report values to the workflow, and to the log for a run by hand."""
    path = os.environ.get('GITHUB_OUTPUT')
    lines = ''.join(f'{name}={value}\n' for name, value in values.items())
    print(lines, end='', flush=True)
    if path:
        with open(path, 'a', encoding='utf-8') as stream:
            stream.write(lines)


def summarize(text):
    path = os.environ.get('GITHUB_STEP_SUMMARY')
    if path:
        with open(path, 'a', encoding='utf-8') as stream:
            stream.write(text.rstrip() + '\n\n')
