#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""What the firmware ships with: the resource size check and the .pbz bundle."""

import argparse
import os
import sys

import wafshim
from wafshim import REPO_ROOT

wafshim.setup_path()

import gitinfo

CYAN = "\033[36m"
RESET = "\033[0m"


def pprint(msg):
    print(f"{CYAN}{msg}{RESET}")


def build_dir(config_path):
    pbl_cli = os.path.join(REPO_ROOT, "tools", "libs", "pbl-cli")
    if pbl_cli not in sys.path:
        sys.path.insert(0, pbl_cli)
    from pbl.build import BuildDir

    return BuildDir(os.path.dirname(os.path.abspath(config_path)), REPO_ROOT)


def max_resources_size(config_path):
    from pbl import flash_layout

    regions = flash_layout.regions(build_dir(config_path))
    if "SYSTEM_RESOURCES_BANK_0" not in regions:
        sys.exit("size-resources: the board has no system-resources-bank-0 partition")
    return regions["SYSTEM_RESOURCES_BANK_0"][1]


def version_info():
    revision = gitinfo.get_git_revision()
    if revision["TAG"] != "?":
        return revision["TAG"], int(revision["TIMESTAMP"]), revision["COMMIT"]
    return "dev", 0, ""


def cmd_size_resources(args):
    maximum = max_resources_size(args.config)
    actual = os.path.getsize(args.pbpack)

    bar_width = 20
    filled = min(bar_width, round(bar_width * actual / maximum))
    bar = "#" * filled
    pprint(
        f"Resources: [{bar:<{bar_width}}] {100 * actual / maximum:6.2f}% "
        f"({actual}/{maximum} bytes)\n"
    )
    if actual > maximum:
        sys.exit(f"Resources are too large for target board {actual} > {maximum}")


def cmd_bundle(args):
    import mkbundle

    config = build_dir(args.config).config
    if config.get("CONFIG_MODDABLE_XIP"):
        import io
        import struct
        from pathlib import Path

        cmake_tools = os.path.join(REPO_ROOT, "tools", "cmake")
        if cmake_tools not in sys.path:
            sys.path.insert(0, cmake_tools)
        from alloy import unpack_runtime
        from elftools.elf.elffile import ELFFile
        from pbpack import ResourcePack

        if not args.resources or not args.elf:
            sys.exit(
                "Alloy PBZ requires matching ELF and resources containing the runtime"
            )
        resources = Path(args.resources).read_bytes()
        if len(resources) > max_resources_size(args.config):
            sys.exit("Alloy resources exceed the device resource bank")
        pack = ResourcePack.deserialize(io.BytesIO(resources), is_system=True)
        with open(args.elf, "rb") as stream:
            elf = ELFFile(stream)
            metadata = elf.get_section_by_name(".alloy_resources")
            runtime = elf.get_section_by_name(".alloy")
            expected = struct.pack(
                "<III", pack.crc, pack.timestamp, len(pack.table_entries)
            )
            if metadata is None or metadata.data() != expected or runtime is None:
                sys.exit("Alloy resources do not match the linked firmware")
            payload = pack.contents[pack.table_entries[-1].content_index]
            if unpack_runtime(payload) != runtime.data():
                sys.exit("Alloy resource contains a different runtime")

    version_string, version_ts, version_commit = version_info()
    fw_type = "recovery" if config.get("CONFIG_FIRMWARE_AREA_RECOVERY") else "normal"
    # The slot a PBLBOOT firmware runs from
    slot = None
    if fw_type == "normal" and config.get("CONFIG_BOOT_PBLBOOT"):
        slot = config["CONFIG_FIRMWARE_SLOT"]

    bundle = mkbundle.PebbleBundle()
    try:
        bundle.add_firmware(
            args.firmware,
            fw_type,
            version_ts,
            version_commit,
            args.board,
            version_string,
            slot,
        )
    except mkbundle.MissingFileException as e:
        sys.exit(f"Error: Missing file {e.filename}, have you built the firmware yet?")

    if args.resources:
        bundle.add_resources(args.resources, version_ts)
    if not config.get("CONFIG_RELEASE") and config.get("CONFIG_LOG_HASHED"):
        bundle.add_loghash(args.loghash)
    bundle.add_license(os.path.join(REPO_ROOT, "LICENSE"))
    if fw_type == "normal" and args.layouts:
        bundle.add_layouts(args.layouts)

    out_file = os.path.join(
        args.outdir,
        "{}_{}_{}{}.pbz".format(
            fw_type,
            args.board,
            version_string,
            "" if slot is None else f"_slot{slot}",
        ),
    )
    bundle.write(out_file)
    pprint(f"Writing bundle to: {out_file}")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("size-resources")
    p.add_argument("--config", required=True)
    p.add_argument("--pbpack", required=True)
    p.set_defaults(func=cmd_size_resources)

    p = sub.add_parser("bundle")
    p.add_argument("--config", required=True)
    p.add_argument("--firmware", required=True)
    p.add_argument("--board", required=True)
    p.add_argument("--outdir", required=True)
    p.add_argument("--resources")
    p.add_argument("--elf")
    p.add_argument("--loghash")
    p.add_argument("--layouts")
    p.set_defaults(func=cmd_bundle)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
