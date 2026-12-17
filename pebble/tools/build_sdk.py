#!/usr/bin/env python
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Standalone SDK generation script.

Generates SDK files for one or more Pebble platforms without requiring
a configured firmware build.

Usage:
    python pebble/tools/build_sdk.py basalt            # Single platform
    python pebble/tools/build_sdk.py aplite basalt     # Multiple platforms
    python pebble/tools/build_sdk.py all               # All platforms
"""

import argparse
import os
import shutil
import sys
from os import path

PEBBLE_TOOLS = path.dirname(path.abspath(__file__))
REPO_ROOT = path.dirname(path.dirname(PEBBLE_TOOLS))
sys.path.insert(0, path.join(REPO_ROOT, "tools"))
sys.path.insert(0, path.join(PEBBLE_TOOLS, "generate_native_sdk"))
sys.path.insert(0, PEBBLE_TOOLS)

from generate_pebble_native_sdk_files import generate_native_sdk
from pebble_sdk_platform import pebble_platforms

FROZEN_DIR = path.join(REPO_ROOT, "pebble", "sdk", "frozen")


def build_sdk_for_platform(platform_name, output_dir):
    if platform_name not in pebble_platforms:
        raise SystemExit(
            "Unknown platform '{}'. Available: {}".format(
                platform_name, ", ".join(sorted(pebble_platforms.keys()))
            )
        )

    print(f"=== Building SDK for {platform_name} ===")

    platform_dir = path.join(output_dir, platform_name)
    sdk_include_dir = path.join(platform_dir, "include")
    sdk_lib_dir = path.join(platform_dir, "lib")
    pbl_output_src_dir = path.join(output_dir, "src")

    for d in (sdk_include_dir, sdk_lib_dir, path.join(pbl_output_src_dir, "pebble")):
        os.makedirs(d, exist_ok=True)

    # A frozen platform's headers are those it was frozen with.
    frozen = path.join(FROZEN_DIR, platform_name, "include")
    if path.isdir(frozen):
        shutil.copytree(frozen, sdk_include_dir, dirs_exist_ok=True)
        print("    Copied the frozen headers; libpebble.a is the pre-built one")
        print(f"    Output: {platform_dir}")
        return

    generate_native_sdk(REPO_ROOT, pbl_output_src_dir, sdk_include_dir, sdk_lib_dir, platform_name)

    print(f"    Output: {platform_dir}")


def main():
    parser = argparse.ArgumentParser(
        description="Generate Pebble SDK files for one or more platforms "
        "without a configured firmware build."
    )
    parser.add_argument(
        "platforms",
        nargs="+",
        help="Platform name(s) to build, or 'all' for every platform.",
    )
    parser.add_argument(
        "--output-dir",
        default=path.join(REPO_ROOT, "build", "sdk"),
        help="Root output directory (default: build/sdk)",
    )
    args = parser.parse_args()

    if "all" in args.platforms:
        platforms = sorted(pebble_platforms.keys())
    else:
        platforms = args.platforms

    for p in platforms:
        build_sdk_for_platform(p, args.output_dir)

    print(f"\nDone. SDK(s) generated in {args.output_dir}")


if __name__ == "__main__":
    main()
