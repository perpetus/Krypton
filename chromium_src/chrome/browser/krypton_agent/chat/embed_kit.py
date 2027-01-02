"""Generate the in-browser render kit from local assets and pinned libraries."""

import gzip
import hashlib
import json
import re
import sys
from pathlib import Path

# A library is addressed without its version, so that an update can't break a
# drawing that was saved with the old one.
LIBRARY = re.compile(rb"(?:kit/1|[.])/(lib/[\w.@-]+/[\w./-]*)")


def check_libraries(assets):
    """Every library that the kit and its guides name has to be there."""
    for name, data in assets.items():
        if name.startswith("lib/"):
            continue
        for match in LIBRARY.finditer(data):
            path = match.group(1).decode()
            found = path in assets if not path.endswith("/") else any(
                asset.startswith(path) for asset in assets)
            if not found:
                raise ValueError(f"{name} names {path}, which isn't in the kit")


def main():
    output, vendor_root, *owned_paths = map(Path, sys.argv[1:])
    manifest = json.loads((vendor_root / "sha256.json").read_text(encoding="utf-8"))
    assets = {
        (f"guides/{path.name}" if path.parent.name == "guides" else path.name):
        path.read_bytes() for path in owned_paths
    }
    for relative_path, expected in manifest.items():
        package, filename = relative_path.split("/")
        directory = vendor_root / package
        data = (directory / filename).read_bytes()
        if hashlib.sha256(data).hexdigest() != expected:
            raise ValueError(f"Wrong render kit digest for {relative_path}")
        assets[f"lib/{package}/{filename}"] = data
    check_libraries(assets)
    lines = [
        "#include <cstdint>\n#include <string_view>\n",
        '#include "base/containers/span.h"\n',
        "namespace krypton_agent::chat_assets {\n",
        "struct KitAsset { std::string_view path; base::span<const uint8_t> gzip; };\n",
    ]
    entries = []
    for index, (name, data) in enumerate(sorted(assets.items())):
        symbol = f"kKit{index}"
        compressed = gzip.compress(data, mtime=0)
        lines.append(f"inline constexpr uint8_t {symbol}[] = {{\n")
        for start in range(0, len(compressed), 24):
            lines.append(",".join(str(byte) for byte in compressed[start:start + 24]) +
                         ",\n")
        lines.append("};\n")
        entries.append(f'{{"kit/1/{name}", {symbol}}},\n')
    lines.extend(["inline constexpr KitAsset kKitAssets[] = {\n", *entries,
                  "};\n}  // namespace krypton_agent::chat_assets\n"])
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("".join(lines), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
