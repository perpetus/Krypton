#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Pack a finished hosted build so that people can unpack and start it.

This is a test package: no installer, no updates and no trusted signature. Sets
the step output package to the file it made.
"""

import argparse
from fnmatch import fnmatch
import os
from pathlib import Path
import shutil
import subprocess
import sys

import build_environment
from targets import OUTPUT, SOURCE, WORK, layout, parse, set_outputs
from krypton import ui_runtime

# Inputs of tests and debugging that GN also counts as runtime files.
_SKIP = ('gen/*', 'pyproto/*', 'angledata/*', '*.pdb', '*.dSYM*', '*.info', '*.TOC',
         '*VkICD_mock_icd*', '*VkLayer_*', 'dbghelp.dll', 'dbgcore.dll', 'msdia140.dll')
# Modules the browser loads by name, so its own dependencies don't list them.
_WINDOWS_MODULES = (
    'krypton_speech.dll', 'krypton_speech_manifest.json', 'krypton_translate.dll',
    'krypton_translation_manifest.json', 'onnxruntime.dll', 'msvcp140.dll', 'msvcp140_1.dll',
    'vcruntime140.dll', 'vcruntime140_1.dll')


def _runtime_files(target):
    """Files the browser needs beside it, relative to the output folder."""
    listing = subprocess.run([target.gn, 'desc', str(OUTPUT), '//chrome:chrome', 'runtime_deps'],
                             capture_output=True, text=True, encoding='utf-8', cwd=SOURCE,
                             env=build_environment.variables(target))
    if listing.returncode:
        raise SystemExit(f"GN couldn't list the runtime files:\n{listing.stdout}{listing.stderr}")
    names = {line.strip().removeprefix('./') for line in listing.stdout.splitlines()}
    names = {name for name in names if name and not name.startswith('../') and
             not any(fnmatch(name, pattern) for pattern in _SKIP)}
    if str(target) == 'windows-x64':
        names.update(_WINDOWS_MODULES, (path.as_posix() for path in ui_runtime.RUNTIME_FILES))
    missing = sorted(name for name in names if not (OUTPUT / name).exists())
    if missing:
        raise SystemExit(f'Runtime files are missing from the build: {", ".join(missing)}')
    return sorted(names)


def _copy(names, folder):
    for name in names:
        source, destination = OUTPUT / name, folder / name
        destination.parent.mkdir(parents=True, exist_ok=True)
        if source.is_dir():
            shutil.copytree(source, destination, symlinks=True, dirs_exist_ok=True)
        else:
            shutil.copy2(source, destination)


def _pack_windows(target, folder):
    _copy(_runtime_files(target), folder)
    return Path(shutil.make_archive(str(folder), 'zip', folder.parent, folder.name))


def _pack_linux(target, folder):
    # The sandbox helper is packed under the name the browser looks for.
    _copy([name for name in _runtime_files(target) if name != 'chrome_sandbox'], folder)
    shutil.copy2(OUTPUT / 'chrome_sandbox', folder / 'chrome-sandbox')
    strip = SOURCE / 'third_party/llvm-build/Release+Asserts/bin/llvm-strip'
    for path in folder.rglob('*'):
        if path.is_file() and not path.is_symlink():
            with path.open('rb') as stream:
                binary = stream.read(4) == b'\x7fELF'
            if binary:
                subprocess.run([str(strip), '--strip-unneeded', str(path)], check=True)
    package = folder.with_name(folder.name + '.tar.xz')
    subprocess.run(['tar', '-cJf', str(package), '-C', str(folder.parent), folder.name],
                   check=True, env={**os.environ, 'XZ_OPT': '-T0'})
    return package


def _pack_macos(_, folder):
    application = folder / 'Krypton.app'
    folder.mkdir(parents=True)
    subprocess.run(['ditto', str(OUTPUT / application.name), str(application)], check=True)
    # macOS refuses to start changed or unsigned code on Apple processors; this
    # signature names nobody, so people still confirm the first start.
    subprocess.run(['codesign', '--force', '--deep', '--sign', '-', str(application)], check=True)
    subprocess.run(['codesign', '--verify', '--deep', '--strict', str(application)], check=True)
    package = folder.with_name(folder.name + '.zip')
    subprocess.run(['ditto', '-c', '-k', '--keepParent', str(application), str(package)],
                   check=True)
    return package


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--target', type=parse, required=True)
    args = parser.parse_args()
    version = layout.KRYPTON_VERSION.read_text(encoding='utf-8').strip()
    folder = WORK / 'package' / f'krypton-{version}-{args.target}-test'
    if folder.exists():
        raise SystemExit(f'{folder} already exists')
    package = {'windows': _pack_windows, 'linux': _pack_linux,
               'macos': _pack_macos}[args.target.system](args.target, folder)
    print(f'Packed {package.name}: {package.stat().st_size / 1e6:.0f} MB')
    set_outputs(package=package.as_posix(), name=package.name)


if __name__ == '__main__':
    sys.exit(main())
