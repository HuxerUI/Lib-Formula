#!/usr/bin/env python3
"""Generate src/default_math_font_data.cpp from an OpenType MATH font file."""

from __future__ import annotations

import argparse
from pathlib import Path


def generate(font_path: Path, output_path: Path) -> None:
    data = font_path.read_bytes()
    output_path.parent.mkdir(parents=True, exist_ok=True)
    with output_path.open("w", encoding="utf-8", newline="\n") as out:
        out.write("#include <cstddef>\n")
        out.write("#include <cstdint>\n")
        out.write("#include <span>\n\n")
        out.write("namespace huxerui::formula::detail {\n\n")
        out.write("#if !defined(HUXERUI_FORMULA_EMBED_DEFAULT_FONT) || HUXERUI_FORMULA_EMBED_DEFAULT_FONT\n\n")
        out.write(f"alignas(4) constexpr std::uint8_t kDefaultMathFontBytes[{len(data)}] = {{\n")
        per_line = 16
        for offset in range(0, len(data), per_line):
            chunk = data[offset : offset + per_line]
            formatted = ", ".join(f"0x{b:02X}" for b in chunk)
            out.write(f"    {formatted},\n")
        out.write("};\n\n")
        out.write("std::span<const std::uint8_t> EmbeddedDefaultMathFontBytes() noexcept {\n")
        out.write("  return kDefaultMathFontBytes;\n")
        out.write("}\n\n")
        out.write("#else\n\n")
        out.write("std::span<const std::uint8_t> EmbeddedDefaultMathFontBytes() noexcept {\n")
        out.write("  return {};\n")
        out.write("}\n\n")
        out.write("#endif\n\n")
        out.write("} // namespace huxerui::formula::detail\n")


def main() -> int:
    parser = argparse.ArgumentParser(description="Embed an OpenType MATH font into a C++ translation unit.")
    parser.add_argument("--input", required=True, type=Path, help="Input .otf or .ttf font file")
    parser.add_argument("--output", required=True, type=Path, help="Output .cpp source path")
    args = parser.parse_args()
    generate(args.input, args.output)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
