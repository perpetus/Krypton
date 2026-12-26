# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Draw Krypton's macOS icons from the same artwork as the Windows ones.

Chromium checks in a compiled catalog (Assets.car) and an .icns file beside the
bitmaps they come from. This replaces the bitmaps and builds both again, so it
needs Xcode's actool.
"""

from pathlib import Path
import shutil
import subprocess
import tempfile

from PIL import Image

from krypton import layout

ARTWORK = layout.KRYPTON_RESOURCES / 'core' / 'branding' / 'app_icon' / 'raw.png'
MINIMUM_MACOS = '13.0'
# macOS icons leave a margin: the shape covers 824 of the 1024 px canvas.
SHAPE = 824 / 1024


def _draw(artwork, size):
    shape = max(1, round(size * SHAPE))
    icon = Image.new('RGBA', (size, size))
    offset = (size - shape) // 2
    icon.paste(artwork.resize((shape, shape), Image.Resampling.LANCZOS), (offset, offset))
    return icon


def apply(source_tree):
    """Replace the app and document icons in a prepared source tree."""
    theme = Path(source_tree) / 'chrome' / 'app' / 'theme' / 'chromium' / 'mac'
    catalog = theme / 'Assets.xcassets'
    bitmaps = sorted(catalog.rglob('*.png'))
    if not bitmaps:
        raise ValueError(f'No icon bitmaps to replace in {catalog}')
    artwork = Image.open(ARTWORK).convert('RGBA')
    for path in bitmaps:
        with Image.open(path) as original:
            size = original.width
        _draw(artwork, size).save(path, optimize=True)
    _draw(artwork, 1024).save(theme / 'app.icns')
    with tempfile.TemporaryDirectory() as folder:
        output = Path(folder)
        # The catalog alone, without Chromium's own AppIcon.icon beside it.
        subprocess.run([
            'xcrun', 'actool', '--errors', '--warnings', '--platform', 'macosx',
            '--target-device', 'mac', '--minimum-deployment-target', MINIMUM_MACOS,
            '--app-icon', 'AppIcon',
            '--output-partial-info-plist', str(output / 'icon.plist'),
            '--compile', str(output), str(catalog),
        ], check=True)
        shutil.copyfile(output / 'Assets.car', theme / 'Assets.car')
    print(f'Krypton: drew {len(bitmaps)} macOS icon bitmaps')
