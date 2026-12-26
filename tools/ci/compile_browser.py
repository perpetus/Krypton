#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Compile one stage of a hosted build.

Krypton's own and patched files come first, because a mistake there shows
within hours instead of days. An error never stops the files beside it, so
one stage reports every error and leaves as much finished work as it can.

With --split, a stage stops after the generated files when much is left to
compile; several machines then compile a part each (--part), and the next stage
merges the parts and links.

Sets the step outputs finished (true or false), status, and parts: the --part
values of the machines to start now, as a JSON list.
"""

import argparse
import json
import os
import re
import subprocess
import sys
import time

import build_graph
import owned_outputs
from run_ninja import Result, run
from targets import OUTPUT, SOURCE, WORK, layout, parse, set_outputs, summarize

# A hosted job ends after six hours. What is left after this many seconds packs
# and uploads the progress.
_COMPILE_UNTIL = {'windows': 290 * 60, 'linux': 305 * 60, 'macos': 305 * 60}
_ERROR = re.compile(r'\berror\b', re.I)
# Fewer missing objects than this compile sooner on the machine that has them.
_WORTH_SPLITTING = 2500
# What one compile needs, on average, among the largest files.
_BYTES_PER_JOB = 2.3 * 1024 ** 3


def _environment(target):
    """Visual Studio's variables on Windows; elsewhere the build needs none."""
    if target.system != 'windows':
        return os.environ.copy()
    sys.path.insert(0, str(layout.ROOT))
    import build  # pylint: disable=import-outside-toplevel
    script = build._get_vcvars_path()  # pylint: disable=protected-access
    environment = build._build_environment()  # pylint: disable=protected-access
    listing = subprocess.run(f'call "{script}" >nul && set', shell=True, check=True,
                             capture_output=True, text=True, env=environment).stdout
    environment = dict(line.split('=', 1) for line in listing.splitlines() if '=' in line)
    environment['DEPOT_TOOLS_WIN_TOOLCHAIN'] = '0'
    return environment


def _job_limit(target):
    """Fewer jobs than Ninja would pick where they don't fit in memory.

    A hosted Mac has 7 GB: with Ninja's five jobs the largest files swapped and
    took ten times as long as on Linux, or more.
    """
    if target.system != 'macos':
        return []
    memory = int(subprocess.run(['sysctl', '-n', 'hw.memsize'], check=True,
                                capture_output=True, text=True).stdout)
    return ['-j', str(min(os.cpu_count() + 2, max(2, int(memory / _BYTES_PER_JOB))))]


def _report(target, phase, result):
    if not result.failures:
        summarize(f'**{target}, {phase}:** {result.status}')
        return
    lines = [f'**{target}, {phase}:** {len(result.failures)} failed commands', '', '```text']
    for failure in result.failures[:25]:
        errors = [line for line in failure[1:] if _ERROR.search(line)]
        lines += [failure[0][:200]] + [f'  {line[:300]}' for line in errors[:6]]
    summarize('\n'.join(lines + ['```']))


class Compiler:
    """Runs Ninja for one stage, until the stage's time is up."""

    def __init__(self, target, started):
        self._target = target
        self._environment = _environment(target)
        self._deadline = started + _COMPILE_UNTIL[target.system]
        # Ninja keeps going after an error, and usually picks the number of jobs.
        self._ninja = [target.ninja, '-C', str(OUTPUT), '-k', '0', *_job_limit(target)]

    def run(self, phase, goals, graph=None):
        if time.time() >= self._deadline:
            return Result('paused')
        result = run([*self._ninja, *(('-f', graph) if graph else ()), *goals], SOURCE,
                     self._environment, self._deadline, WORK / 'compile.log')
        _report(self._target, phase, result)
        return result


def _make_generated(compiler, targets):
    """Make what the objects read. Returns the result and how many are missing."""
    generated, objects = build_graph.Graph(OUTPUT).split(targets)
    if not generated or not objects:
        return Result('finished'), 0
    print(f'Making {len(generated)} generated files', flush=True)
    graph = build_graph.write_target(OUTPUT, build_graph.GENERATED, generated)
    result = compiler.run('generated files', [build_graph.GENERATED], graph)
    return result, build_graph.share(objects, OUTPUT, 1, 1)[1]


def _compile_part(compiler, targets, part, count):
    _, objects = build_graph.Graph(OUTPUT).split(targets)
    names, missing = build_graph.share(objects, OUTPUT, part, count)
    print(f'Compiling part {part} of {count}; {missing} of {len(objects)} objects are missing',
          flush=True)
    graph = build_graph.write_target(OUTPUT, build_graph.PART, names)
    return compiler.run(f'part {part} of {count}', [build_graph.PART], graph)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--target', type=parse, required=True)
    parser.add_argument('--started', type=int, required=True,
                        help='when the job began, in seconds since 1970')
    parser.add_argument('--scope', choices=('browser', 'own-code'), default='browser',
                        help="own-code stops after Krypton's own and patched files")
    parser.add_argument('--split', type=int, default=0,
                        help='how many machines may compile parts at the same time')
    parser.add_argument('--part', help='compile only one part, such as 2/5')
    parser.add_argument('--build-targets', nargs='*', default=[],
                        help="what to build instead of the target's usual browser")
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    targets = args.build_targets or args.target.build_targets
    compiler = Compiler(args.target, args.started)
    parts = []
    if args.part:
        result = _compile_part(compiler, targets, *map(int, args.part.split('/')))
    else:
        count = owned_outputs.write_graph(args.target.ninja, targets)
        print(f"Compiling the {count} files that Krypton owns or patches", flush=True)
        result = compiler.run("Krypton's own files", [owned_outputs.TARGET], owned_outputs.GRAPH)
        if result.status == 'finished' and args.scope == 'browser' and args.split > 1:
            result, missing = _make_generated(compiler, targets)
            if result.status == 'finished' and missing >= _WORTH_SPLITTING:
                parts = [f'{part}/{args.split}' for part in range(1, args.split + 1)]
        if result.status == 'finished' and args.scope == 'browser' and not parts:
            result = compiler.run('whole browser', targets)
    finished = result.status == 'finished' and not parts
    set_outputs(finished=str(finished).lower(), status=result.status, parts=json.dumps(parts))
    return 1 if result.status == 'failed' else 0


if __name__ == '__main__':
    sys.exit(main())
