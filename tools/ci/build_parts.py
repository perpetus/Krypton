#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Move what one of several machines compiled to the machine that links.

Every machine starts from the same saved progress (saved_progress.py), so a
part holds only the outputs that this machine added or changed, and its share
of Ninja's two logs.

  begin  remember the outputs that exist before this machine compiles
  save   pack what it added; works after a failed compile too
  merge  add the parts to restored progress, before configuring; sets the step
         output count
"""

import argparse
import json
from pathlib import Path
import sys
import tarfile
import time

import ninja_deps
import run_ninja
from saved_progress import (RESTORED, TABLES, add_text, apply_times, output_entries, read_times,
                            table_text)
import source_times
from targets import OUTPUT, SOURCE, WORK, parse, set_outputs
import zstd_stream

_BEFORE = WORK / 'before-part.tsv'
_LOG = '.ninja_log'
_DEPENDENCIES = '.ninja_deps'


def _times():
    # Ninja's own files travel as tables, and the files that configure the build
    # are written again on every machine.
    return {name: stat.st_mtime_ns for name, stat in output_entries()[0]
            if not name.startswith('.ninja') and not name.endswith('.ninja')}


def begin():
    WORK.mkdir(parents=True, exist_ok=True)
    _BEFORE.write_text(''.join(f'{moment}\t{name}\n' for name, moment in _times().items()),
                       encoding='utf-8', newline='\n')


def save(target, number, path):
    run_ninja.stop_leftover(WORK)
    start = time.monotonic()
    before = read_times(_BEFORE)
    added = {name: moment for name, moment in _times().items() if before.get(name) != moment}
    machine = source_times.measure(
        ninja_deps.outside_files(OUTPUT / _DEPENDENCIES, OUTPUT, SOURCE))
    path.parent.mkdir(parents=True, exist_ok=True)
    with zstd_stream.writer(path) as packed, \
            tarfile.open(fileobj=packed, mode='w|', format=tarfile.PAX_FORMAT,
                         bufsize=1024 * 1024) as archive:
        add_text(archive, 'info.json', json.dumps({'target': str(target)}))
        add_text(archive, 'machine.tsv', table_text(machine))
        add_text(archive, 'outputs.tsv', ''.join(
            f'{moment}\t{name}\n' for name, moment in added.items()))
        for name in (_LOG, _DEPENDENCIES):
            archive.add(OUTPUT / name, f'{TABLES}/{name}')
        for name in added:
            archive.add(OUTPUT / name, f'out/{name}', recursive=False)
    print(f'Saved {len(added)} outputs: {path.stat().st_size / 1e9:.2f} GB in '
          f'{time.monotonic() - start:.0f} s')
    set_outputs(number=number)


def _extract(target, path, folder):
    """Unpack one part: its outputs into place, its tables into folder."""
    with zstd_stream.reader(path) as packed, \
            tarfile.open(fileobj=packed, mode='r|', bufsize=1024 * 1024) as archive:
        for member in archive:
            top, _, name = member.name.partition('/')
            if top not in (TABLES, 'out') or not name:
                raise SystemExit(f'Unexpected file in a part: {member.name}')
            member.name = name
            if member.islnk():
                member.linkname = member.linkname.removeprefix('out/')
            if top == 'out' and not member.isdir():
                # An older version may be a hard link to another output.
                (OUTPUT / name).unlink(missing_ok=True)
            archive.extract(member, folder if top == TABLES else OUTPUT, filter='tar')
            if name == 'info.json' and top == TABLES:
                info = json.loads((folder / name).read_text(encoding='utf-8'))
                if info['target'] != str(target):
                    raise SystemExit(f'This part belongs to {info["target"]}.')


def _add_log(path, seen):
    """Append the lines of a part's build log that aren't in seen yet."""
    with path.open(encoding='utf-8', newline='') as stream:
        added = [line for line in stream if line not in seen and line.endswith('\n')]
    with (OUTPUT / _LOG).open('a', encoding='utf-8', newline='') as stream:
        stream.writelines(added)
    seen.update(added)


def merge(target, folder):
    parts = sorted(folder.rglob('*.tar.zst'))
    set_outputs(count=len(parts))
    if not parts:
        print('No other machine compiled a part')
        return
    begin_time = time.monotonic()
    moments = read_times(RESTORED / 'outputs.tsv')
    machine = source_times.read(RESTORED / 'machine.tsv')
    dependencies = ninja_deps.read(OUTPUT / _DEPENDENCIES)
    with (OUTPUT / _LOG).open(encoding='utf-8', newline='') as stream:
        seen = set(stream)
    outputs = 0
    for number, path in enumerate(parts, 1):
        tables = RESTORED / f'part-{number}'
        _extract(target, path, tables)
        path.unlink()
        added = read_times(tables / 'outputs.tsv')
        outputs += len(added)
        moments |= added
        machine = source_times.read(tables / 'machine.tsv') | machine
        # Each log also repeats the shared beginning; only outputs that this
        # part made may replace a record.
        dependencies |= {name: record for name, record in
                         ninja_deps.read(tables / _DEPENDENCIES).items() if name in added}
        _add_log(tables / _LOG, seen)
    ninja_deps.write(dependencies, OUTPUT / _DEPENDENCIES)
    source_times.write(machine, RESTORED / 'machine.tsv')
    apply_times(moments)
    (RESTORED / 'info.json').touch()
    print(f'Merged {outputs} outputs from {len(parts)} machines in '
          f'{time.monotonic() - begin_time:.0f} s')


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=('begin', 'save', 'merge'))
    parser.add_argument('--target', type=parse, required=True)
    parser.add_argument('--part', help='which part this is, such as 2/5 (save)')
    parser.add_argument('--archive', type=Path, help='the file to write (save)')
    parser.add_argument('--folder', type=Path, help='where the parts are (merge)')
    args = parser.parse_args()
    if args.command == 'begin':
        begin()
    elif args.command == 'save':
        if not args.archive or not args.part:
            parser.error('save needs --part and --archive')
        save(args.target, args.part.partition('/')[0], args.archive)
    elif not args.folder:
        parser.error('merge needs --folder')
    else:
        merge(args.target, args.folder)


if __name__ == '__main__':
    sys.exit(main())
