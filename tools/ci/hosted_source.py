#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Get, prepare and configure the browser source for one hosted build.

  key        report the cache key of the source archives
  fetch      download and check the source archives
  prepare    unpack and patch them; on a runner, also delete the archives to
             make room and install the packages the Linux source asks for
  configure  write the build files

Windows uses build.py; Linux and macOS use build_unix.py with the files in
their own repository (--platform-dir).
"""

import argparse
import hashlib
import os
from pathlib import Path
import shutil
import subprocess
import sys

from targets import SOURCE, layout, parse, set_outputs


def _command(args):
    kind = [] if args.release else ['--test-build']
    if args.target.system == 'windows':
        # Every hosted build uses all processors; the limits in
        # flags.krypton.local-links.gn are for a PC that is also in use.
        command = ['build.py', '--resume', '--automatic-jobs', *kind]
        if args.target.cpu == 'arm64':
            command.append('--arm')
        if args.interface_runtime:
            command += ['--krypton-ui-runtime', str(args.interface_runtime.resolve())]
        return command
    return ['build_unix.py', '--platform-dir', str(args.platform_dir.resolve()),
            '--cpu', args.target.cpu, *kind]


def _run(args, stop):
    subprocess.run([sys.executable, *_command(args), stop], cwd=layout.ROOT, check=True)


def _key(args):
    """Both processors of a system use the same archives."""
    windows = args.target.system == 'windows'
    platform = [layout.HELIUM_WINDOWS / name for name in ('downloads.x64.ini', 'downloads.ini')] \
        if windows else [args.platform_dir / 'downloads.ini']
    digest = hashlib.sha256()
    for path in (layout.HELIUM / 'downloads.ini', layout.HELIUM / 'deps.ini',
                 layout.KRYPTON_DEPS, *platform):
        digest.update(path.read_bytes().replace(b'\r\n', b'\n'))
    set_outputs(key=f'archives-{args.target.system}-{layout.chromium_version()}-'
                    f'{digest.hexdigest()[:16]}')


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('command', choices=('key', 'fetch', 'prepare', 'configure'))
    parser.add_argument('--target', type=parse, required=True)
    parser.add_argument('--platform-dir', type=Path)
    parser.add_argument('--interface-runtime', type=Path,
                        help='prebuilt interface, for windows-x64')
    parser.add_argument('--release', action='store_true',
                        help='also make what flags.krypton.test-builds.gn leaves out')
    args = parser.parse_args()
    if args.target.system != 'windows' and not args.platform_dir:
        parser.error(f'{args.target} needs --platform-dir')
    if args.command == 'key':
        _key(args)
    elif args.command == 'fetch':
        _run(args, '--fetch-only')
    elif args.command == 'prepare':
        _run(args, '--prepare-only')
        if os.environ.get('GITHUB_ACTIONS') == 'true':
            shutil.rmtree(layout.DOWNLOAD_CACHE)
            if args.target.system == 'linux':
                subprocess.run([sys.executable, str(SOURCE / 'build/install-build-deps.py'),
                                '--no-prompt', '--no-syms', '--no-arm', '--no-chromeos-fonts'],
                               check=True)
    else:
        _run(args, '--configure-only')


if __name__ == '__main__':
    sys.exit(main())
