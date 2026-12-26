# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Read and write Ninja's dependency log without running Ninja."""

import os
import struct

_HEADER = b'# ninjadeps\n'
_VERSION = 4
_DEPENDENCIES = 0x80000000


def _records(log):
    """(is a list of dependencies, content) of every record."""
    data = log.read_bytes()
    if data[:len(_HEADER)] != _HEADER or \
            struct.unpack_from('<i', data, len(_HEADER))[0] != _VERSION:
        raise ValueError(f'{log} is not a Ninja dependency log of version {_VERSION}')
    position = len(_HEADER) + 4
    while position + 4 <= len(data):
        size = struct.unpack_from('<I', data, position)[0]
        position += 4
        length = size & ~_DEPENDENCIES
        if position + length > len(data):
            return  # An interrupted build can leave a half-written record.
        yield bool(size & _DEPENDENCIES), data[position:position + length]
        position += length


def _name(content):
    # A name padded with zeros, then a four-byte checksum.
    return content[:-4].rstrip(b'\0').decode('utf-8')


def paths(log):
    """Every path the log names, relative to the build folder as Ninja stores it."""
    return (_name(content) for dependencies, content in _records(log) if not dependencies)


def read(log):
    """{output: (its time, the files it was made from)}; the newest record counts."""
    names, table = [], {}
    for dependencies, content in _records(log):
        if not dependencies:
            names.append(_name(content))
            continue
        output, low, high, *inputs = struct.unpack(f'<{len(content) // 4}I', content)
        table[names[output]] = (high << 32 | low, [names[item] for item in inputs])
    return table


def write(table, log):
    """Write a log that holds exactly the records of table."""
    numbers = {}
    with log.open('wb') as stream:
        stream.write(_HEADER + struct.pack('<i', _VERSION))

        def number(name):
            if name not in numbers:
                data = name.encode('utf-8')
                data += b'\0' * (-len(data) % 4)
                numbers[name] = len(numbers)
                stream.write(struct.pack('<I', len(data) + 4) + data +
                             struct.pack('<I', ~numbers[name] & 0xffffffff))
            return numbers[name]

        for output, (moment, inputs) in table.items():
            content = [number(output), moment & 0xffffffff, moment >> 32, *map(number, inputs)]
            stream.write(struct.pack(f'<I{len(content)}I', len(content) * 4 | _DEPENDENCIES,
                                     *content))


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
