# Copyright 2026 The Krypton Authors
# Use of this source code is governed by the GPL-3.0 license in LICENSE.
"""Verify the host headers against the public ABI amalgamation."""

import re
from pathlib import Path


# Keep this to the fragments required by host headers and their includes.
FRAGMENTS = (
    "core/macros.h",
    "core/types.h",
    "core/window.h",
    "tabs.h",
    "theme.h",
    "menus.h",
    "multi_page.h",
    "ui.h",
)
_SECTION = re.compile(rb"(?m)^/\* abi/([^\n]+) \*/\n")
_INCLUDE = re.compile(rb'(?m)^#include "krypton_ui/abi/([^"\n]+)"\n')
_END = b"#endif /* KRYPTON_UI_ABI_H_ */"


def verify(contract: Path, checkout: Path) -> None:
    """Require matching fragments before preparing or using the host tree."""
    data = contract.read_bytes()
    chunks = _SECTION.split(data)
    if not chunks[-1].rstrip().endswith(_END):
        raise ValueError(f"{contract} has no ABI amalgamation terminator")
    chunks[-1] = chunks[-1].rstrip().removesuffix(_END)
    sections = dict(zip(chunks[1::2], chunks[2::2]))
    source = checkout / "modules/abi/include/krypton_ui"
    if source.is_dir() and (source / "abi.h").read_bytes() != data:
        raise ValueError(f"{contract} differs from the KryptonUI contract")
    seen = set()
    for name in FRAGMENTS:
        path = contract.parent / "abi" / name
        fragment = path.read_bytes()
        if sections.get(name.encode(), b"").rstrip() != _INCLUDE.sub(
            b"", fragment
        ).rstrip():
            raise ValueError(f"{path} differs from its amalgamated declaration")
        if not set(_INCLUDE.findall(fragment)) <= seen:
            raise ValueError(f"{path} depends on an unavailable ABI fragment")
        if source.is_dir() and (source / "abi" / name).read_bytes() != fragment:
            raise ValueError(f"{path} differs from the KryptonUI fragment")
        seen.add(name.encode())
