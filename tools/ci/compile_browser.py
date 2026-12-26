#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Compile one stage of a hosted build.

Krypton's own and patched files come first, because a mistake there shows
within hours instead of days. An error never stops the files beside it, so
one stage reports every error and leaves as much finished work as it can.

Sets the step outputs finished (true or false) and status.
"""

import argparse
import os
import re
import subprocess
import sys
import time

import owned_outputs
from run_ninja import Result, run
from targets import OUTPUT, SOURCE, WORK, layout, parse, set_outputs, summarize

# A hosted job ends after six hours. What is left after this many seconds packs
# and uploads the progress.
_COMPILE_UNTIL = {'windows': 290 * 60, 'linux': 305 * 60, 'macos': 305 * 60}
_ERROR = re.compile(r'\berror\b', re.I)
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


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--target', type=parse, required=True)
    parser.add_argument('--started', type=int, required=True,
                        help='when the job began, in seconds since 1970')
    parser.add_argument('--scope', choices=('browser', 'own-code'), default='browser',
                        help="own-code stops after Krypton's own and patched files")
    parser.add_argument('--build-targets', nargs='*', default=[],
                        help="what to build instead of the target's usual browser")
    args = parser.parse_args()
    WORK.mkdir(parents=True, exist_ok=True)
    targets = args.build_targets or args.target.build_targets
    environment = _environment(args.target)
    deadline = args.started + _COMPILE_UNTIL[args.target.system]
    # Ninja keeps going after an error, and usually picks the number of jobs.
    ninja = [args.target.ninja, '-C', str(OUTPUT), '-k', '0', *_job_limit(args.target)]
    log = WORK / 'compile.log'

    count = owned_outputs.write_graph(args.target.ninja, targets)
    print(f"Compiling the {count} files that Krypton owns or patches", flush=True)
    result = run([*ninja, '-f', owned_outputs.GRAPH, owned_outputs.TARGET], SOURCE, environment,
                 deadline, log)
    _report(args.target, "Krypton's own files", result)
    if result.status == 'finished' and args.scope == 'browser':
        result = run([*ninja, *targets], SOURCE, environment, deadline, log) \
            if time.time() < deadline else Result('paused')
        _report(args.target, 'whole browser', result)
    set_outputs(finished=str(result.status == 'finished').lower(), status=result.status)
    return 1 if result.status == 'failed' else 0


if __name__ == '__main__':
    sys.exit(main())
