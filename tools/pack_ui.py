#!/usr/bin/env python3
"""Gzip the gateway page into a C header the firmware serves."""

import gzip
import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
SRC = ROOT / "firmware" / "gateway" / "ui" / "index.html"
OUT = ROOT / "firmware" / "gateway" / "src" / "ui_gz.hpp"


def main() -> None:
    raw = SRC.read_bytes()
    packed = gzip.compress(raw, mtime=0)
    lines = ["#pragma once", "", "#include <cstddef>", "#include <cstdint>", "",
             "namespace funkmelder {", "", "static const uint8_t kUiGzip[] = {"]
    row = []
    for i, byte in enumerate(packed):
        row.append(f"0x{byte:02x}")
        if len(row) == 16:
            lines.append("    " + ", ".join(row) + ",")
            row = []
    if row:
        lines.append("    " + ", ".join(row) + ",")
    lines.append("};")
    lines.append(f"static const std::size_t kUiGzipSize = {len(packed)};")
    lines.append("")
    lines.append("}  // namespace funkmelder")
    lines.append("")
    OUT.write_text("\n".join(lines))
    print(f"ui {len(raw)} -> {len(packed)} bytes")


if __name__ == "__main__":
    main()
