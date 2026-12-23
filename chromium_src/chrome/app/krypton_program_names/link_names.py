# Copyright 2026 The Krypton Authors
# You can use, redistribute, and/or modify this source code under
# the terms of the GPL-3.0 license that can be found in the LICENSE file.

"""Gives a program more names: hard links to the first path at all the others."""

import os
import sys


def main():
    program, *names = sys.argv[1:]
    for name in names:
        new = name + '.new'
        if os.path.lexists(new):
            os.unlink(new)
        os.link(program, new)
        try:
            os.replace(new, name)
        except PermissionError as error:
            os.unlink(new)
            sys.exit(f'Could not replace {name}. Close Krypton first. ({error})')
        if not os.path.samefile(program, name):
            sys.exit(f'{name} is not a link to {program}.')


if __name__ == '__main__':
    main()
