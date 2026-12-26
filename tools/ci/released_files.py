#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Place the prebuilt Windows x64 modules from Krypton's latest release.

The interface and the speech and translation engines are built outside this
repository. A hosted browser build takes the released copies: the engines go
into the prepared source, checked against the hashes the browser requires, and
the interface into a runtime folder for build.py --krypton-ui-runtime.

Needs the gh and 7z commands.
"""

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile

from targets import SOURCE, layout
from krypton import ui_runtime

REPOSITORY = 'perpetus/krypton-windows'
_BROWSER = layout.KRYPTON_CHROMIUM_SRC / 'chrome/browser'
_ENGINE = re.compile(r'kEngineSize = (\d+);.*?kEngineSha256\[\] =\s*"([0-9a-f]{64})"', re.S)
_DEPENDENCY = re.compile(r'\{"([\w.]+)", (\d+),\s*"([0-9a-f]{64})"\}')


def _digest(path):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, 'sha256').hexdigest()


def _pins(header, engine):
    """[(name, size, sha256)] that the browser accepts for an engine."""
    text = (_BROWSER / header).read_text(encoding='utf-8')
    size, digest = _ENGINE.search(text).groups()
    return [(name, int(length), expected) for name, length, expected in
            [(engine, size, digest), *_DEPENDENCY.findall(text)]]


def _download(folder):
    """The full update package, checked against the digest GitHub recorded."""
    release = json.loads(subprocess.run(
        ['gh', 'release', 'view', '-R', REPOSITORY, '--json', 'tagName,assets'],
        check=True, capture_output=True, text=True, encoding='utf-8').stdout)
    version = release['tagName'].removeprefix('v')
    name = f'KryptonUpdate-{version}-win-x64.7z'
    expected = next(asset['digest'] for asset in release['assets'] if asset['name'] == name)
    subprocess.run(['gh', 'release', 'download', release['tagName'], '-R', REPOSITORY,
                    '-p', name, '-D', str(folder)], check=True)
    if f'sha256:{_digest(folder / name)}' != expected:
        raise SystemExit(f'{name} differs from its published digest')
    return folder / name


def _extract(archive, folder, *names):
    subprocess.run(['7z', 'x', '-y', '-bso0', '-bsp0', f'-o{folder}', str(archive), *names],
                   check=True)


def _installed_folder(package, folder):
    """Unpack the browser archive inside the package; return its version folder."""
    _extract(package, folder, '-r', 'krypton.7z')
    archive = next(folder.rglob('krypton.7z'))
    _extract(archive, folder / 'browser')
    return next(folder.joinpath('browser').rglob('ui_legacy.dll')).parent


def _place(pins, source, destination):
    destination.mkdir(parents=True, exist_ok=True)
    for name, size, digest in pins:
        path = source / name
        if path.stat().st_size != size or _digest(path) != digest:
            raise SystemExit(f'The released {name} is not the one this browser accepts')
        shutil.copyfile(path, destination / name)


def _write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n', encoding='utf-8')


def _place_engines(source):
    speech = _pins('krypton_speech/engine_manifest.h', 'krypton_speech.dll')
    destination = SOURCE / 'krypton_speech_runtime'
    _place(speech, source, destination)
    _write_json(destination / 'krypton_speech_manifest.json', {
        'files': [{'name': name, 'size': size, 'sha256': digest}
                  for name, size, digest in speech]})
    translation = _pins('krypton_translate/engine_manifest.h', 'krypton_translate.dll')
    destination = SOURCE / 'krypton_translate_runtime'
    _place(translation, source, destination)
    (name, size, digest), = translation
    _write_json(destination / 'krypton_translation_manifest.json',
                {'path': name, 'size': size, 'sha256': digest})


def _place_interface(source, destination):
    for relative in ui_runtime.RUNTIME_FILES:
        target = destination / relative
        target.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(source / relative, target)
    # A released interface works with a newer browser: the contract only grows.
    ui_runtime.write_manifest(destination, layout.KRYPTON_UI_ABI)


def main():
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--interface', type=Path, metavar='DIR',
                        help='also put the released interface runtime here')
    parser.add_argument('--package', type=Path, help='use this update package, already checked')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(dir=layout.BUILD_DIR) as folder:
        folder = Path(folder)
        installed = _installed_folder(args.package or _download(folder), folder)
        _place_engines(installed)
        if args.interface:
            _place_interface(installed, args.interface)
    print('Placed the released modules')


if __name__ == '__main__':
    sys.exit(main())
