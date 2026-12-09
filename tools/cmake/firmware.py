#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Firmware image steps: the syscall check and the QEMU flash images."""

import argparse
import os
import re
import subprocess
import sys

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

CYAN = "\033[36m"
RESET = "\033[0m"


def pprint(msg):
    print(f"{CYAN}{msg}{RESET}")


def _flash_regions(config_path):
    pbl_cli = os.path.join(REPO_ROOT, "tools", "libs", "pbl-cli")
    if pbl_cli not in sys.path:
        sys.path.insert(0, pbl_cli)
    from pbl import flash_layout
    from pbl.build import BuildDir

    build = BuildDir(os.path.dirname(os.path.abspath(config_path)), REPO_ROOT)
    return flash_layout.regions(build)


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


def cmd_qemu_image_micro(args):
    from intelhex import IntelHex

    pprint(f"Writing micro flash image to {args.output}")
    img = IntelHex(args.input)
    img.padding = 0xFF
    flash_end = ((img.maxaddr() + 511) // 512) * 512
    img.tobinfile(args.output, start=0x00000000, end=flash_end - 1)


def cmd_qemu_image_spi(args):
    image = bytearray(b"\xff" * (32 * 1024 * 1024))
    regions = _flash_regions(args.config) if args.place else {}
    for place in args.place:
        partition, path = place.split("=", 1)
        name = partition.upper().replace("-", "_")
        if name not in regions:
            sys.exit(f"qemu-image-spi: the board has no {partition} partition")
        offset, size = regions[name]
        with open(path, "rb") as f:
            data = f.read()
        if len(data) > size:
            sys.exit(f"qemu-image-spi: {path} does not fit {partition}")
        image[offset : offset + len(data)] = data

    pprint(f"Writing SPI flash image to {args.output}")
    with open(args.output, "wb") as f:
        f.write(image)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("check-syscalls")
    p.add_argument("--elf", required=True)
    p.add_argument("--objdump", required=True)
    p.add_argument("--legacy")
    p.set_defaults(func=cmd_check_syscalls)

    p = sub.add_parser("qemu-image-micro")
    p.add_argument("--input", required=True)
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_qemu_image_micro)

    p = sub.add_parser("qemu-image-spi")
    p.add_argument("--config", required=True)
    p.add_argument("--place", action="append", default=[], metavar="PARTITION=FILE")
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_qemu_image_spi)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
