#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Give a hosted runner enough memory for the browser's final link.

Chromium reserves 30 GB (Linux) and 45 GB (Windows) for that link, and a hosted
machine has 16 GB. Running out can end the whole job, and with it the progress
of that stage. macOS grows its own swap files.

It changes the machine it runs on, so it only works inside GitHub Actions. The
build can succeed without it: a failure prints a warning and nothing more.
"""

import ctypes
import os
from pathlib import Path
import subprocess
import sys

_GIGABYTES = 32
_LINUX_FILE = Path('/krypton.swap')
_WINDOWS_FOLDER = Path('D:/krypton-paging')
_CREATE_PAGEFILE_PRIVILEGE = 15


def _add_linux_swap():
    for command in (['fallocate', '-l', f'{_GIGABYTES}G', str(_LINUX_FILE)],
                    ['chmod', '600', str(_LINUX_FILE)],
                    ['mkswap', str(_LINUX_FILE)],
                    ['swapon', str(_LINUX_FILE)]):
        subprocess.run(['sudo', *command], check=True)
    subprocess.run(['free', '-g'], check=True)


class _UnicodeString(ctypes.Structure):
    _fields_ = [('length', ctypes.c_ushort), ('maximum_length', ctypes.c_ushort),
                ('buffer', ctypes.c_wchar_p)]


class _MemoryStatus(ctypes.Structure):
    _fields_ = [('length', ctypes.c_uint32), ('load', ctypes.c_uint32)] + [
        (name, ctypes.c_uint64) for name in (
            'total_physical', 'available_physical', 'total_commit', 'available_commit',
            'total_virtual', 'available_virtual', 'available_extended')]


def _commit_limit():
    status = _MemoryStatus(length=ctypes.sizeof(_MemoryStatus))
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
    return status.total_commit / 1024 ** 3


def _add_windows_paging_file():
    before = _commit_limit()
    _WINDOWS_FOLDER.mkdir(exist_ok=True)
    ntdll = ctypes.windll.ntdll
    was_enabled = ctypes.c_ubyte()
    status = ntdll.RtlAdjustPrivilege(_CREATE_PAGEFILE_PRIVILEGE, True, False,
                                      ctypes.byref(was_enabled))
    if status:
        raise OSError(f'RtlAdjustPrivilege returned {status & 0xffffffff:#x}')
    # A file of its own folder adds to the drive's existing paging file, and
    # works at once; the usual setting needs a restart.
    text = '\\??\\' + str(_WINDOWS_FOLDER / 'pagefile.sys')
    name = _UnicodeString(len(text) * 2, len(text) * 2 + 2, text)
    size = ctypes.c_int64(_GIGABYTES * 1024 ** 3)
    status = ntdll.NtCreatePagingFile(ctypes.byref(name), ctypes.byref(size),
                                      ctypes.byref(size), 0)
    if status:
        raise OSError(f'NtCreatePagingFile returned {status & 0xffffffff:#x}')
    print(f'Memory limit: {before:.0f} GB before, {_commit_limit():.0f} GB now')


def main():
    if os.environ.get('GITHUB_ACTIONS') != 'true':
        raise SystemExit('This changes the machine; it only runs in GitHub Actions.')
    try:
        if sys.platform == 'linux':
            _add_linux_swap()
        elif sys.platform == 'win32':
            _add_windows_paging_file()
        else:
            print('This system adds swap files by itself.')
    except (OSError, subprocess.CalledProcessError) as error:
        print(f'::warning::No extra memory for the final link: {error}')


if __name__ == '__main__':
    sys.exit(main())
