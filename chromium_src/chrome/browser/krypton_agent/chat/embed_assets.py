"""Puts the chat page's files into a header, by the names they're served under."""

import sys
from pathlib import Path

DELIMITER = "krypton_asset"


def main():
    output = Path(sys.argv[1])
    lines = [
        "#include <string_view>\n\nnamespace krypton_agent::chat_assets {\n\n",
        "struct PageAsset {\n  std::string_view path;\n  std::string_view body;\n};\n\n",
        "inline constexpr PageAsset kPageAssets[] = {\n",
    ]
    for path in sorted(map(Path, sys.argv[2:]), key=lambda item: item.name):
        data = path.read_text(encoding="utf-8")
        if ")" + DELIMITER + '"' in data:
            raise ValueError(f"Unexpected resource delimiter in {path.name}")
        lines.append(f'{{"{path.name}", R"{DELIMITER}({data}){DELIMITER}"}},\n')
    lines.append("};\n\n}  // namespace krypton_agent::chat_assets\n")
    output.parent.mkdir(parents=True, exist_ok=True)
    output.write_text("".join(lines), encoding="utf-8", newline="\n")


if __name__ == "__main__":
    main()
