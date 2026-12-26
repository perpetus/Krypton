# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Read the file names in Ninja's dependency log without running Ninja."""

import os
import struct

_HEADER = b'# ninjadeps\n'
_VERSION = 4
_DEPENDENCIES = 0x80000000


def paths(log):
    """Every path the log names, relative to the build folder as Ninja stores it."""
    data = log.read_bytes()
    start = len(_HEADER) + 4
    if data[:len(_HEADER)] != _HEADER or \
            struct.unpack_from('<i', data, len(_HEADER))[0] != _VERSION:
        raise ValueError(f'{log} is not a Ninja dependency log of version {_VERSION}')
    position = start
    while position + 4 <= len(data):
        size = struct.unpack_from('<I', data, position)[0]
        position += 4
        length = size & ~_DEPENDENCIES
        if position + length > len(data):
            return  # An interrupted build can leave a half-written record.
        if not size & _DEPENDENCIES:
            # A name padded with zeros, then a four-byte checksum.
            yield data[position:position + length - 4].rstrip(b'\0').decode('utf-8')
        position += length


def outside_files(log, output, source):
    """Real paths of the inputs that belong to the machine, such as SDK headers."""
    root = os.path.realpath(source) + os.sep
    found = set()
    for path in paths(log):
        # Nearly every name is in the source tree or generated beside the log.
        if path.startswith(('gen/', 'obj/')) or \
                (path.startswith('../../') and not path.startswith('../../../')):
            continue
        real = os.path.realpath(os.path.join(output, path))
        if not real.startswith(root) and os.path.isfile(real):
            found.add(real)
    return sorted(found)
