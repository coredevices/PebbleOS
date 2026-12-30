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
    for line in symbols.splitlines():
        m = re.match(r"^([0-9a-f]{8}) (.{7}) .*\s(\S+)$", line)
        if m:
            addrs.setdefault(m.group(3), int(m.group(1), 16))
    start = addrs["__syscall_text_start__"]
    end = addrs["__syscall_text_end__"]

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
            "ARCH_SYSCALL_FROM_USER() is only valid in a syscall stub body or a "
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


def cmd_stamp_alloy(args):
    import struct
    import zlib
    from pathlib import Path

    tools_dir = os.path.join(REPO_ROOT, "pebble", "tools")
    if tools_dir not in sys.path:
        sys.path.insert(0, tools_dir)

    from alloy import append_runtime
    from elftools.elf.elffile import ELFFile
    from resources.types.resource_ball import ResourceBall

    regions = _flash_regions(args.config)
    if "SYSTEM_RESOURCES_BANK_0" not in regions:
        sys.exit("stamp-alloy: the board has no system-resources-bank-0 partition")
    max_resources = regions["SYSTEM_RESOURCES_BANK_0"][1]

    with open(args.input, "r+b") as f:
        elf = ELFFile(f)
        alloy = elf.get_section_by_name(".alloy")
        checksum = elf.get_section_by_name(".alloy_crc")
        metadata = elf.get_section_by_name(".alloy_resources")
        if alloy is None or checksum is None or checksum.data_size != 4:
            sys.exit("stamp-alloy: missing Alloy image or checksum section")
        if metadata is None or metadata.data_size != 12:
            sys.exit("stamp-alloy: missing Alloy resource metadata section")
        fw_ver = elf.get_section_by_name(".fw_version")
        if fw_ver is not None:
            fw_ver_end = fw_ver["sh_addr"] + fw_ver.data_size
            for seg in elf.iter_segments():
                if (
                    seg["p_type"] == "PT_LOAD"
                    and seg["p_filesz"] > 0
                    and seg["p_paddr"] != alloy["sh_addr"]
                    and seg["p_paddr"] + seg["p_filesz"] > fw_ver_end
                ):
                    sys.exit(
                        f"stamp-alloy: load segment at {seg['p_paddr']:#x} extends past "
                        f".fw_version ({fw_ver_end:#x}), breaking bootloader footer validation"
                    )
        alloy_bytes = alloy.data()
        resources, resource_crc, timestamp, resource_id = append_runtime(
            Path(args.resources).read_bytes(),
            alloy_bytes,
            len(ResourceBall.load(args.resource_ball).get_all_declarations()) + 1,
        )
        if len(resources) > max_resources:
            sys.exit(
                f"stamp-alloy: Alloy resource pack is too large ({len(resources)} > {max_resources})"
            )
        crc = zlib.crc32(alloy_bytes) & 0xFFFFFFFF
        f.seek(checksum["sh_offset"])
        f.write(struct.pack("<I", crc))
        f.seek(metadata["sh_offset"])
        f.write(struct.pack("<III", resource_crc, timestamp, resource_id))
        Path(args.output_resources).write_bytes(resources)


def cmd_qemu_image_alloy(args):
    regions = _flash_regions(args.config)
    if "ALLOY" not in regions:
        sys.exit("qemu-image-alloy: the board has no alloy partition")
    offset, size = regions["ALLOY"]
    with open(args.alloy, "rb") as f:
        alloy = f.read()
    if not 0 < len(alloy) <= size:
        sys.exit("qemu-image-alloy: Alloy image does not fit in alloy partition")
    if os.path.getsize(args.output) != 32 * 1024 * 1024:
        sys.exit("qemu-image-alloy: expected an existing 32 MiB QEMU flash image")

    resources = None
    res_offset = res_size = 0
    if args.resources:
        if "SYSTEM_RESOURCES_BANK_0" not in regions:
            sys.exit("qemu-image-alloy: the board has no system-resources-bank-0 partition")
        res_offset, res_size = regions["SYSTEM_RESOURCES_BANK_0"]
        with open(args.resources, "rb") as f:
            resources = f.read()
        if len(resources) > res_size:
            sys.exit("qemu-image-alloy: system resources do not fit in bank 0")

    with open(args.output, "r+b") as f:
        f.seek(offset)
        f.write(alloy)
        if resources is not None:
            f.seek(res_offset)
            f.write(resources)
            if "SYSTEM_RESOURCES_BANK_1" in regions:
                bank1_offset, bank1_size = regions["SYSTEM_RESOURCES_BANK_1"]
                f.seek(bank1_offset)
                f.write(b"\xff" * min(4096, bank1_size))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("check-syscalls")
    p.add_argument("--elf", required=True)
    p.add_argument("--objdump", required=True)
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

    p = sub.add_parser("stamp-alloy")
    p.add_argument("--input", required=True)
    p.add_argument("--config", required=True)
    p.add_argument("--resources", required=True)
    p.add_argument("--output-resources", required=True)
    p.add_argument("--resource-ball", required=True)
    p.set_defaults(func=cmd_stamp_alloy)

    p = sub.add_parser("qemu-image-alloy")
    p.add_argument("--config", required=True)
    p.add_argument("--alloy", required=True)
    p.add_argument("--resources")
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_qemu_image_alloy)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
