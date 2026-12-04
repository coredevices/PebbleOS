#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Firmware image steps: size and syscall checks, bundling and QEMU flash images."""

import argparse
import os
import re
import subprocess
import sys

import wafshim
from wafshim import REPO_ROOT

wafshim.setup_path()

import gitinfo

CYAN = "\033[36m"
RESET = "\033[0m"


def pprint(msg):
    print(f"{CYAN}{msg}{RESET}")


def read_config(path):
    config = {}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, value = line.split("=", 1)
            if value.startswith('"') and value.endswith('"'):
                value = value[1:-1]
            config[key] = value
    return config


def enabled(config, key):
    return config.get(key) == "y"


def _flash_regions(config_path):
    pbl_cli = os.path.join(REPO_ROOT, "tools", "libs", "pbl-cli")
    if pbl_cli not in sys.path:
        sys.path.insert(0, pbl_cli)
    from pbl import flash_layout
    from pbl.build import BuildDir

    build = BuildDir(os.path.dirname(os.path.abspath(config_path)), REPO_ROOT)
    return flash_layout.regions(build)


def max_resources_size(config_path):
    regions = _flash_regions(config_path)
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


def cmd_check_syscalls(args):
    symbols = subprocess.run(
        [args.objdump, "-t", args.elf], check=True, capture_output=True, text=True
    ).stdout
    addrs = {}
    funcs = {}
    for line in symbols.splitlines():
        m = re.match(r"^([0-9a-f]{8}) (.{7}) .*\s(\S+)$", line)
        if m:
            addrs.setdefault(m.group(3), int(m.group(1), 16))
            if "F" in m.group(2):
                funcs[m.group(3)] = int(m.group(1), 16)
    start = addrs["__syscall_text_start__"]
    checked = addrs["__syscall_checked_text_start__"]
    end = addrs["__syscall_text_end__"]

    legacy = set()
    if args.legacy:
        with open(args.legacy) as f:
            legacy = {ln.strip() for ln in f if ln.strip() and not ln.startswith("#")}
    unlisted = sorted(n for n, a in funcs.items() if start <= a < checked and n not in legacy)
    if unlisted:
        sys.exit(
            "New syscalls must be defined with PBL_SYSCALL, not DEFINE_SYSCALL: "
            + ", ".join(unlisted)
        )
    converted = sorted(n for n, a in funcs.items() if checked <= a < end and n in legacy)
    if converted:
        sys.exit(
            f"Defined with PBL_SYSCALL, remove from {args.legacy}: " + ", ".join(converted)
        )

    disasm = subprocess.run(
        [args.objdump, "-d", "--no-show-raw-insn", args.elf],
        check=True,
        capture_output=True,
        text=True,
    ).stdout
    func_re = re.compile(r"^[0-9a-f]+ <(.+)>:$")
    callers = set()
    func = None
    for line in disasm.splitlines():
        m = func_re.match(line)
        if m:
            func = m.group(1)
        elif "<arch_syscall_returns_to_user>" in line:
            callers.add(func)

    bad = sorted(
        f
        for f in callers
        if not (f.startswith("__") and start <= addrs.get(f[2:], -1) < end)
    )
    if bad:
        sys.exit(
            "PRIVILEGE_WAS_ELEVATED is only valid in a DEFINE_SYSCALL body or a "
            "PBL_ALWAYS_INLINE helper, but is evaluated in: " + ", ".join(bad)
        )


def cmd_bundle(args):
    import mkbundle

    config = read_config(args.config)
    version_string, version_ts, version_commit = version_info()
    fw_type = "recovery" if enabled(config, "CONFIG_FIRMWARE_AREA_RECOVERY") else "normal"
    # The slot a PBLBOOT firmware runs from
    slot = None
    if fw_type == "normal" and enabled(config, "CONFIG_BOOT_PBLBOOT"):
        slot = int(config["CONFIG_FIRMWARE_SLOT"])

    bundle = mkbundle.PebbleBundle()
    try:
        bundle.add_firmware(
            args.firmware, fw_type, version_ts, version_commit, args.board,
            version_string, slot,
        )
    except mkbundle.MissingFileException as e:
        sys.exit(f"Error: Missing file {e.filename}, have you built the firmware yet?")

    if args.resources:
        bundle.add_resources(args.resources, version_ts)
    if not enabled(config, "CONFIG_RELEASE") and enabled(config, "CONFIG_LOG_HASHED"):
        bundle.add_loghash(args.loghash)
    bundle.add_license(os.path.join(REPO_ROOT, "LICENSE"))
    if fw_type == "normal" and args.layouts:
        bundle.add_layouts(args.layouts)

    out_file = os.path.join(
        args.outdir,
        "{}_{}_{}{}.pbz".format(
            fw_type, args.board, version_string,
            "" if slot is None else f"_slot{slot}",
        ),
    )
    bundle.write(out_file)
    pprint(f"Writing bundle to: {out_file}")


def cmd_qemu_image_micro(args):
    from intelhex import IntelHex

    pprint(f"Writing micro flash image to {args.output}")
    img = IntelHex(args.input)
    img.padding = 0xFF
    flash_end = ((img.maxaddr() + 511) // 512) * 512
    img.tobinfile(args.output, start=0x00000000, end=flash_end - 1)


def qemu_resources_offset(config_path):
    regions = _flash_regions(config_path)
    if "SYSTEM_RESOURCES_BANK_0" not in regions:
        sys.exit("qemu-image-spi: the board has no system-resources-bank-0 partition")
    return regions["SYSTEM_RESOURCES_BANK_0"][0]


def cmd_qemu_image_spi(args):
    image_size = 32 * 1024 * 1024
    resources = b""
    resources_begin = 0
    if args.pbpack:
        with open(args.pbpack, "rb") as f:
            resources = f.read()
        resources_begin = qemu_resources_offset(args.config)

    pprint(f"Writing SPI flash image to {args.output}")
    with open(args.output, "wb") as f:
        # Pad the region ahead of the system resources with 0xff
        f.write(b"\xff" * resources_begin)
        f.write(resources)
        f.write(b"\xff" * (image_size - resources_begin - len(resources)))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("size-resources")
    p.add_argument("--config", required=True)
    p.add_argument("--pbpack", required=True)
    p.set_defaults(func=cmd_size_resources)

    p = sub.add_parser("check-syscalls")
    p.add_argument("--elf", required=True)
    p.add_argument("--objdump", required=True)
    p.add_argument("--legacy")
    p.set_defaults(func=cmd_check_syscalls)

    p = sub.add_parser("bundle")
    p.add_argument("--config", required=True)
    p.add_argument("--firmware", required=True)
    p.add_argument("--board", required=True)
    p.add_argument("--outdir", required=True)
    p.add_argument("--resources")
    p.add_argument("--loghash")
    p.add_argument("--layouts")
    p.set_defaults(func=cmd_bundle)

    p = sub.add_parser("qemu-image-micro")
    p.add_argument("--input", required=True)
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_qemu_image_micro)

    p = sub.add_parser("qemu-image-spi")
    p.add_argument("--config", required=True)
    p.add_argument("--pbpack")
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_qemu_image_spi)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
