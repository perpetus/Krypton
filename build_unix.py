#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.
"""
Krypton build script for Linux and macOS

Prepares the source in the same order as build.py does for Windows: the shared
upstream archive and patches, then the system's own patches, then Krypton's
patches and files. What belongs to one system comes from its repository
(krypton-linux or krypton-macos), named by --platform-dir:

  downloads.ini                    the system's part of the source archive
  flags.<linux|macos>.gn           its GN args
  patches/series                   its patches, if it needs any
"""

import argparse
import hashlib
import os
from pathlib import Path
import platform
import subprocess
import sys

import build
from build import (ENCODING, downloads, domain_substitution, generate_resources, get_logger,
                   helium_version, i18n_apply, layout, name_substitution, official_ublock,
                   patches, product_version, prune_binaries, replace_resources, branding)
from _common import ExtractorEnum

SYSTEMS = {'Linux': 'linux', 'Darwin': 'macos'}
GN = {'linux': 'buildtools/linux64/gn', 'macos': 'buildtools/mac/gn'}
TARGETS = {'linux': ('chrome', 'chrome_sandbox'), 'macos': ('chrome',)}
# The engines that the other pinned sources build are Windows modules so far.
KRYPTON_DOWNLOADS = ('ublock_origin_official',)


def _platform_patches(platform_dir):
    return layout.parse_series(platform_dir / 'patches')


def _fingerprint(platform_dir):
    """Identity of everything the source was prepared from."""
    digest = hashlib.sha256(build._prepare_fingerprint().encode())  # pylint: disable=protected-access
    for path in (Path(__file__), layout.ROOT / 'tools/krypton/mac_icons.py',
                 platform_dir / 'downloads.ini', *_platform_patches(platform_dir)):
        digest.update(path.name.encode() + b'\0' + path.read_bytes() + b'\0')
    return digest.hexdigest()


def _fetch(platform_dir):
    """Download and check every archive; return them with the parts to unpack."""
    upstream = downloads.DownloadInfo([
        layout.HELIUM / 'downloads.ini', platform_dir / 'downloads.ini',
        layout.HELIUM / 'deps.ini'])
    info = downloads.DownloadInfo([
        layout.HELIUM / 'downloads.ini', platform_dir / 'downloads.ini',
        layout.HELIUM / 'deps.ini', layout.KRYPTON_DEPS])
    components = [*upstream, *KRYPTON_DOWNLOADS]
    layout.DOWNLOAD_CACHE.mkdir(parents=True, exist_ok=True)
    downloads.retrieve_downloads(info, layout.DOWNLOAD_CACHE, components, False)
    try:
        downloads.check_downloads(info, layout.DOWNLOAD_CACHE, components)
    except downloads.HashMismatchError as error:
        raise SystemExit(f'File checksum does not match: {error}') from None
    return info, components


def _prepare(system, platform_dir, source_tree):
    info, components = _fetch(platform_dir)
    source_tree.mkdir(parents=True, exist_ok=True)
    downloads.unpack_downloads(info, layout.DOWNLOAD_CACHE, components, source_tree,
                               {ExtractorEnum.TAR: 'tar'})

    prune_binaries.prune_dirs(source_tree, False, None, keep_build_dependencies=True)
    names = (layout.HELIUM / 'pruning.list').read_text(encoding=ENCODING).splitlines()
    prune_binaries.prune_files(source_tree, tuple(filter(len, names)),
                               keep_build_dependencies=True)

    for selected in (layout.layer_patches('helium'), _platform_patches(platform_dir),
                     layout.layer_patches('krypton')):
        if selected:
            patches.apply_patches(selected, source_tree)
    # Krypton's own files join before substitution, like patched files.
    build._copy_chromium_src(source_tree)  # pylint: disable=protected-access

    domain_substitution.apply_substitution(
        layout.HELIUM / 'domain_regex.list', layout.HELIUM / 'domain_substitution.list',
        source_tree, None)
    name_substitution.do_substitution(source_tree, tarpath=None,
                                      workers=min(32, os.cpu_count()), dry_run=False)
    i18n_apply.apply_translations(source_tree)
    branding.apply(source_tree)

    version = source_tree / 'chrome/VERSION'
    helium_version.check_existing_version(version)
    with version.open('a', encoding=ENCODING) as stream:
        for name, value in helium_version.get_version_parts(
                layout.HELIUM, layout.HELIUM_WINDOWS).items():
            helium_version.append_version(stream, name, value)
    product_version.sync(source_tree)

    resources, _ = build._stage_resources()  # pylint: disable=protected-access
    generate_resources.generate_resources(resources / 'generate_resources.txt', resources)
    replace_resources.copy_resources(resources / 'helium_resources.txt', resources, source_tree)
    if system == 'macos':
        from krypton import mac_icons  # pylint: disable=import-outside-toplevel
        mac_icons.apply(source_tree)
    official_ublock.stage(source_tree, layout.DOWNLOAD_CACHE)


def _gn_args(system, platform_dir, cpu, test_build):
    upstream = '\n'.join((
        f'target_cpu = "{cpu}"',
        (layout.HELIUM / 'flags.gn').read_text(encoding=ENCODING),
        (platform_dir / f'flags.{system}.gn').read_text(encoding=ENCODING)))
    own = [layout.KRYPTON_X64_FLAGS] if (system, cpu) == ('linux', 'x64') else []
    if test_build:
        own.append(layout.KRYPTON_TEST_BUILD_FLAGS)
    return upstream + '\n' + build._krypton_gn_flags(upstream, own)  # pylint: disable=protected-access


def main():
    """CLI Entrypoint"""
    parser = argparse.ArgumentParser(description=__doc__,
                                     formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--platform-dir', required=True, type=Path)
    parser.add_argument('--cpu', choices=('x64', 'arm64'),
                        default='x64' if platform.machine() in ('x86_64', 'AMD64') else 'arm64')
    parser.add_argument('--test-build', action='store_true',
                        help='leave out what flags.krypton.test-builds.gn names, to finish sooner')
    stop = parser.add_mutually_exclusive_group()
    stop.add_argument('--fetch-only', action='store_true',
                      help='download and check the source archives')
    stop.add_argument('--prepare-only', action='store_true',
                      help='stop when the source tree is ready')
    stop.add_argument('--configure-only', action='store_true',
                      help='stop when the build files are ready')
    args = parser.parse_args()
    system = SYSTEMS.get(platform.system())
    if not system:
        parser.error('use build.py on Windows')
    platform_dir = args.platform_dir.resolve()
    layout.check_core_ref()
    product_version.parts()
    if args.fetch_only:
        _fetch(platform_dir)
        return

    source_tree = layout.SOURCE_TREE
    fingerprint = _fingerprint(platform_dir)
    if not (source_tree / 'BUILD.gn').exists():
        _prepare(system, platform_dir, source_tree)
        build._write_state(prepare=fingerprint)  # pylint: disable=protected-access
    elif build._read_state().get('prepare') != fingerprint:  # pylint: disable=protected-access
        parser.error(f'{source_tree} was prepared from different sources; '
                     'move it away to prepare again')
    else:
        get_logger().info('Source tree is current; skipping prepare')
    if args.prepare_only:
        return

    output = source_tree / 'out/Default'
    output.mkdir(parents=True, exist_ok=True)
    (output / 'args.gn').write_text(
        _gn_args(system, platform_dir, args.cpu, args.test_build), encoding=ENCODING)
    subprocess.run([str(source_tree / GN[system]), 'gen', 'out/Default', '--fail-on-unused-args'],
                   cwd=source_tree, check=True)
    if not args.configure_only:
        subprocess.run([str(source_tree / 'third_party/ninja/ninja'), '-C', 'out/Default',
                        *TARGETS[system]], cwd=source_tree, check=True)


if __name__ == '__main__':
    sys.exit(main())
