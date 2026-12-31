#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Puts what the `pebble` tool emulates a platform with into its SDK
directory. See docs/sdk/building.md."""

import argparse
import bz2
import json
import os
import shutil
import sys

sys.path.insert(
    0,
    os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "..", "tools"),
)

from genutil import read_dotconfig


def machine(config):
    """How to launch QEMU for the firmware, in its own build's terms."""
    return {
        # -machine, with its options
        "machine": config["CONFIG_QEMU_MACHINE"],
        # -cpu, or none for the machine's default
        "cpu": config.get("CONFIG_QEMU_CPU") or None,
        # -m, in bytes, or none for the machine's default
        "memory": int(config.get("CONFIG_QEMU_RAM_SIZE", "0"), 0) or None,
        # Whether the machine takes an audiodev
        "audio": config.get("CONFIG_DT_HAS_QEMU_PEBBLE_AUDIO_ENABLED") == "y",
    }


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--platform", required=True, help="SDK platform name")
    parser.add_argument("--config", required=True, help="The firmware's .config")
    parser.add_argument("--elf", required=True, help="The firmware")
    parser.add_argument("--bin", help="Internal-flash binary for XIP builds")
    parser.add_argument("--spi-flash", required=True, help="The SPI flash image")
    parser.add_argument("--layouts", required=True, help="The timeline layouts")
    parser.add_argument("--output", required=True, help="The platform's qemu directory")
    args = parser.parse_args()

    shutil.rmtree(args.output, ignore_errors=True)
    os.makedirs(args.output)

    # XIP builds boot from the internal-flash binary so the runtime comes from
    # the external SPI flash image rather than ELF segments.
    shutil.copy2(
        args.bin or args.elf, os.path.join(args.output, "qemu_micro_flash.bin")
    )
    shutil.copy2(args.elf, os.path.join(args.output, f"{args.platform}_sdk_debug.elf"))
    shutil.copy2(args.layouts, os.path.join(args.output, "layouts.json"))
    with open(os.path.join(args.output, "qemu.json"), "w") as f:
        json.dump(machine(read_dotconfig(args.config)), f, indent=2)
        f.write("\n")
    with (
        open(args.spi_flash, "rb") as src,
        bz2.open(os.path.join(args.output, "qemu_spi_flash.bin.bz2"), "wb") as dst,
    ):
        shutil.copyfileobj(src, dst)


if __name__ == "__main__":
    main()
