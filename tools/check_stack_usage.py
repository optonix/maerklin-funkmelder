#!/usr/bin/env python3
"""Fail if a Funkmelder function uses more stack than the per-target limit.

Reads GCC/Clang .su files produced by -fstack-usage after
`pio run -e node -e gateway_esp32dev -e gateway`.
Only firmware/ and lib/funkmelder/ frames are checked. Arduino, ESP-IDF,
and other third-party records are ignored, including header instantiations
that land in a project .su file.
"""

from __future__ import annotations

import argparse
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / ".pio" / "build"

# Measured maxima on this tree: node 832 B, gateway_esp32dev 960 B, gateway 976 B.
LIMITS = {
    "node": 1024,
    "gateway_esp32dev": 1024,
    "gateway": 1024,
}


def is_project_su(path: Path) -> bool:
    text = path.as_posix()
    return "/src/" in text or "/funkmelder/" in text


def source_of(location: str) -> str:
    # location is file:line:col:signature or file:line:signature
    return location.split(":", 1)[0].replace("\\", "/")


def is_project_source(source: str, su_path: Path) -> bool:
    if "firmware/" in source or "lib/funkmelder/" in source:
        return True
    if "/" in source:
        return False
    # ESP32 toolchains often emit only the basename. Trust the .su location,
    # which is already limited to project objects.
    return is_project_su(su_path)


def parse_su(path: Path) -> list[tuple[int, str, str]]:
    rows: list[tuple[int, str, str]] = []
    for raw in path.read_text(errors="replace").splitlines():
        parts = raw.split("\t")
        if len(parts) < 3:
            continue
        location, size_text, qualifier = parts[0], parts[1], parts[2]
        if not is_project_source(source_of(location), path):
            continue
        try:
            size = int(size_text)
        except ValueError:
            continue
        rows.append((size, qualifier.strip(), location))
    return rows


def check_env(env: str, limit: int) -> int:
    env_dir = BUILD / env
    if not env_dir.is_dir():
        print(f"{env}: missing {env_dir}; build the firmware first", file=sys.stderr)
        return 1
    su_files = [path for path in env_dir.rglob("*.su") if is_project_su(path)]
    if not su_files:
        print(
            f"{env}: no project .su files; compile with -fstack-usage",
            file=sys.stderr,
        )
        return 1

    frames: list[tuple[int, str, str]] = []
    for su in su_files:
        frames.extend(parse_su(su))
    if not frames:
        print(f"{env}: project .su files contained no Funkmelder frames", file=sys.stderr)
        return 1

    frames.sort(reverse=True)
    worst = frames[0]
    print(f"{env}: {len(frames)} frames, max {worst[0]} B (limit {limit} B)")
    print(f"  {worst[0]:5d}  {worst[2]}")

    failed = 0
    for size, qualifier, location in frames:
        if "dynamic" in qualifier:
            print(f"{env}: dynamic stack in {location} ({qualifier})", file=sys.stderr)
            failed = 1
        elif size > limit:
            print(f"{env}: {size} B exceeds {limit} B: {location}", file=sys.stderr)
            failed = 1
    return failed


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "envs",
        nargs="*",
        default=list(LIMITS),
        help="PlatformIO environments to check (default: node gateway_esp32dev gateway)",
    )
    args = parser.parse_args()
    status = 0
    for env in args.envs:
        if env not in LIMITS:
            print(f"unknown environment {env}", file=sys.stderr)
            status = 1
            continue
        status |= check_env(env, LIMITS[env])
    return status


if __name__ == "__main__":
    sys.exit(main())
