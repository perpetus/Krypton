#!/usr/bin/env python3
# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""The environment variables that GN and Ninja need on each system."""

import os
import subprocess
import sys

from targets import layout


def variables(target):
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
    # Otherwise Chromium looks for a copy of Visual Studio that only Google has.
    environment['DEPOT_TOOLS_WIN_TOOLCHAIN'] = '0'
    return environment
