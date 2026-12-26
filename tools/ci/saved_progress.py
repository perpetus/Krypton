#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Pack a hosted build's output folder, and put it back on another machine.

Only out/Default travels. The source is prepared again on each machine, and the
tables in the archive let Ninja see which of its files really changed
(source_times.py), so a build continues after a time limit, a failure, a source
fix or a newer runner image.

  save     pack the output folder; works after a failed compile too
  restore  unpack it into a prepared tree
  index    record the prepared source, applying the restored times if any;
           run it after configuring, which can still add source files
"""

import argparse
import io
import json
import os
from pathlib import Path
import sys
import tarfile
import time

import ninja_deps
import run_ninja
import source_times
from targets import OUTPUT, SOURCE, WORK, layout, parse, set_outputs
import zstd_stream

SOURCE_TABLE = WORK / 'source-times.tsv'
RESTORED = WORK / 'restored'
# Members of the archive before the output folder's own.
TABLES = 'krypton-progress'
# The linker's cache only makes a relink quicker, so it goes in last and stops
# when the file would become awkward to upload.
_CACHE = 'thinlto-cache'
_LIMIT = 8 * 1024 ** 3


def output_entries():
    """(relative name, stat) of everything in the output folder, cache last."""
    entries, cache = [], []
    pending = ['']
    while pending:
        folder = pending.pop()
        with os.scandir(OUTPUT / folder) as found:
            for entry in found:
                name = f'{folder}{entry.name}'
                (cache if name.startswith(_CACHE + '/') else entries).append(
                    (name, entry.stat(follow_symlinks=False)))
                if entry.is_dir(follow_symlinks=False):
                    pending.append(name + '/')
    entries.sort()
    cache.sort(key=lambda item: -item[1].st_mtime_ns)
    return entries, cache


def add_text(archive, name, text):
    data = text.encode('utf-8')
    member = tarfile.TarInfo(f'{TABLES}/{name}')
    member.size = len(data)
    archive.addfile(member, io.BytesIO(data))


def table_text(table):
    return ''.join(f'{moment}\t{digest}\t{name}\n'
                   for name, (digest, moment) in sorted(table.items()))


def save(target, path):
    if not (OUTPUT / 'build.ninja').is_file():
        raise SystemExit('Nothing to save: the build was never configured.')
    run_ninja.stop_leftover(WORK)
    begin = time.monotonic()
    entries, cache = output_entries()
    log = OUTPUT / '.ninja_deps'
    machine = source_times.measure(ninja_deps.outside_files(log, OUTPUT, SOURCE)) \
        if log.is_file() else {}
    path.parent.mkdir(parents=True, exist_ok=True)
    kept = 0
    with zstd_stream.writer(path) as packed, \
            tarfile.open(fileobj=packed, mode='w|', format=tarfile.PAX_FORMAT,
                         bufsize=1024 * 1024) as archive:
        add_text(archive, 'info.json', json.dumps({
            'target': str(target), 'chromium': layout.chromium_version(),
            'run': os.environ.get('GITHUB_RUN_ID', ''),
        }))
        add_text(archive, 'sources.tsv', SOURCE_TABLE.read_text(encoding='utf-8'))
        add_text(archive, 'machine.tsv', table_text(machine))
        add_text(archive, 'outputs.tsv', ''.join(
            f'{stat.st_mtime_ns}\t{name}\n' for name, stat in entries + cache))
        for name, _ in entries:
            archive.add(OUTPUT / name, f'out/{name}', recursive=False)
        for name, _ in cache:
            if path.stat().st_size > _LIMIT:
                break
            archive.add(OUTPUT / name, f'out/{name}', recursive=False)
            kept += 1
    print(f'Saved {len(entries)} outputs, {kept} of {len(cache)} linker cache files and '
          f'{len(machine)} machine files: {path.stat().st_size / 1e9:.2f} GB in '
          f'{time.monotonic() - begin:.0f} s')
    # Part of the artifact's name; see progress_prefix in targets.py.
    set_outputs(chromium=layout.chromium_version())


def read_times(path):
    """{name: modification time} of saved outputs."""
    with path.open(encoding='utf-8') as stream:
        lines = (line.rstrip('\n').split('\t', 1) for line in stream)
        return {name: int(moment) for moment, name in lines}


def apply_times(moments):
    """Give the outputs their saved times.

    Ninja compares exact times, and a folder's own changes as it fills up, so
    this comes after every extracted file and takes the deepest names first.
    """
    for name in sorted(moments, reverse=True):
        file = OUTPUT / name
        if not file.is_symlink() and file.exists():
            os.utime(file, ns=(moments[name], moments[name]))


def restore(target, path):
    if OUTPUT.exists():
        raise SystemExit(f'{OUTPUT} already exists; it is never replaced.')
    begin = time.monotonic()
    OUTPUT.mkdir(parents=True)
    count = 0
    with zstd_stream.reader(path) as packed, \
            tarfile.open(fileobj=packed, mode='r|', bufsize=1024 * 1024) as archive:
        for member in archive:
            top, _, name = member.name.partition('/')
            if top == TABLES:
                member.name = name
                archive.extract(member, RESTORED, filter='tar')
                if name == 'info.json':
                    info = json.loads((RESTORED / name).read_text(encoding='utf-8'))
                    if info['target'] != str(target):
                        raise SystemExit(f'This progress belongs to {info["target"]}.')
            elif top == 'out' and name:
                member.name = name
                if member.islnk():
                    member.linkname = member.linkname.removeprefix('out/')
                archive.extract(member, OUTPUT, filter='tar')
                count += 1
            else:
                raise SystemExit(f'Unexpected file in saved progress: {member.name}')
    apply_times(read_times(RESTORED / 'outputs.tsv'))
    # Changed sources count as edited now: after every restored output, but
    # before GN writes the build files, so they don't make Ninja run GN again.
    (RESTORED / 'info.json').touch()
    print(f'Restored {count} outputs in {time.monotonic() - begin:.0f} s')


def index():
    begin = time.monotonic()
    current = source_times.measure(source_times.tree_files(SOURCE), SOURCE)
    message = f'Indexed {len(current)} source files'
    if (RESTORED / 'sources.tsv').is_file():
        now = (RESTORED / 'info.json').stat().st_mtime_ns
        saved = source_times.read(RESTORED / 'sources.tsv')
        changed, refused = source_times.restore(current, saved, now, SOURCE)
        if refused:
            raise SystemExit(f'Could not set the time of {len(refused)} source files, '
                             f'such as {refused[0]}')
        message += f'; {len(changed)} changed since the saved progress'
        for name in changed[:40]:
            print('  changed:', name)
        saved = source_times.read(RESTORED / 'machine.tsv')
        changed, refused = source_times.restore(source_times.measure(saved), saved, now)
        # The build stays correct without these times; it only repeats more.
        message += f'; {len(changed)} of {len(saved)} machine files changed'
        if refused:
            message += f', {len(refused)} kept a new time'
    source_times.write(current, SOURCE_TABLE)
    print(f'{message} ({time.monotonic() - begin:.0f} s)')


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=('save', 'restore', 'index'))
    parser.add_argument('--target', type=parse, required=True)
    parser.add_argument('--archive', type=Path)
    args = parser.parse_args()
    if args.command == 'index':
        index()
    elif not args.archive:
        parser.error(f'{args.command} needs --archive')
    elif args.command == 'save':
        save(args.target, args.archive)
    else:
        restore(args.target, args.archive)


if __name__ == '__main__':
    sys.exit(main())
