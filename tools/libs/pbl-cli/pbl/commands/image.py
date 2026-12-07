# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import shlex
import sys

from pbl import lock
from pbl.command import PblCommand
from pbl.runners.sftool import flash_xip_base


class _ImageCommand(PblCommand):
    """Writes one partition over the serial imaging protocol."""

    group = "device"
    partition = None
    region = None

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        parser.add_argument("--tty", help="tty for serial imaging (default: the lab's)")
        parser.add_argument(
            "--force-console",
            action="store_true",
            help="Force imaging over the console even where sftool would be used",
        )
        return parser

    def _tool(self, build, args):
        """The imaging tool this build's SoC and protocol call for."""
        if build.config.CONFIG_SOC_SF32LB52 and not args.force_console:
            return "sftool_flash_imaging"
        return "console_flash_imaging"

    def _image(self, build, args, path):
        tty = args.tty
        if not tty:
            device = self.lab_device(build)
            if device is None or not device.serial:
                self.die("no device to image: pass --tty, or add the device to a lab")
            tty = device.serial
            self.inf(f"lab: device {device.name} ({device.board})")

        tool_name = self._tool(build, args)
        tool = self.script("tools", tool_name + ".py")
        tool_args = ""
        if tool_name == "sftool_flash_imaging":
            offset, _ = build.flash_region(self.region)
            tool_args = f"--address {flash_xip_base(build) + offset:#x} "
        self.inf(f'writing "{path}" to {tty}')
        with self.holding([(lock.serial_key(tty), f"serial port {tty}")]):
            self.check_shell(
                f"{shlex.quote(sys.executable)} {tool} -t {shlex.quote(tty)} "
                f"{tool_args}-p {self.partition} {shlex.quote(path)}",
                "imaging failed",
            )


class ImageResources(_ImageCommand):
    partition = "resources"
    # The bank the firmware checks first
    region = "SYSTEM_RESOURCES_BANK_0"

    def __init__(self):
        super().__init__("image_resources", "Image the system resources over serial")

    def do_run(self, args, unknown):
        build = self.build_dir()
        self._image(build, args, build.pbpack)


class ImageRecovery(_ImageCommand):
    partition = "firmware"
    region = "SAFE_FIRMWARE"

    def __init__(self):
        super().__init__("image_recovery", "Image the recovery firmware over serial")

    def do_add_parser(self, parser_adder):
        parser = super().do_add_parser(parser_adder)
        parser.add_argument(
            "--file",
            type=os.path.abspath,
            help="Binary to write (default: the build's firmware)",
        )
        return parser

    def do_run(self, args, unknown):
        build = self.build_dir()
        self._image(build, args, args.file or build.bin)
