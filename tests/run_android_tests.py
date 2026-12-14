#!/usr/bin/env python3
"""
Push and execute cross-compiled Android native test binaries for Lib-Formula via adb.

Usage:
    python tests/run_android_tests.py --build-dir <cmake-android-build-dir> [--serial <adb-device>]
"""

from __future__ import annotations

import argparse
import subprocess
import sys
from pathlib import Path


def run_adb(args: list[str], serial: str | None) -> int:
    cmd = ["adb"]
    if serial:
        cmd.extend(["-s", serial])
    cmd.extend(args)
    return subprocess.call(cmd)


def main() -> int:
    parser = argparse.ArgumentParser(description="Run Lib-Formula Android test binaries on a device or emulator.")
    parser.add_argument("--build-dir", required=True, type=Path, help="CMake build directory containing Android test binaries")
    parser.add_argument("--serial", default=None, help="Optional adb device serial")
    args = parser.parse_args()

    remote_dir = "/data/local/tmp/huxerui_formula_tests"
    if run_adb(["shell", f"mkdir -p {remote_dir}"], args.serial) != 0:
        return 1

    binaries = ["formula_contract_tests", "formula_ui_tests"]
    executed = 0
    for name in binaries:
        candidate = args.build_dir / "tests" / name
        if not candidate.is_file():
            candidate = args.build_dir / name
        if not candidate.is_file():
            continue
        remote_bin = f"{remote_dir}/{name}"
        if run_adb(["push", str(candidate), remote_bin], args.serial) != 0:
            return 1
        if run_adb(["shell", f"chmod +x {remote_bin} && {remote_bin}"], args.serial) != 0:
            return 1
        executed += 1

    if executed == 0:
        print(f"No Android test binaries found under {args.build_dir}", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
