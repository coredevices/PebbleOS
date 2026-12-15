# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os

from pbl.command import PblCommand


class Configure(PblCommand):
    group = "build"

    def __init__(self):
        super().__init__(
            "configure",
            "Configure the build directory",
            "Run CMake for a board, for the firmware or for the application "
            "in the given directory. Anything this command does not recognize "
            "is passed straight to CMake, so Kconfig symbols can be overridden "
            "with -DCONFIG_FOO=y.",
            accepts_unknown_args=True,
        )

    def _boards(self):
        """The boards to offer, or None when they cannot be listed (which
        is not fatal: --board still reaches CMake)."""
        try:
            from tools import boards

            return boards.available_boards(self.workspace.topdir, self.workspace.root)
        except (AttributeError, ImportError, OSError, TypeError, ValueError):
            return None

    def _addons(self):
        """The add-ons to offer, or None when they cannot be listed."""
        try:
            from tools.devicetree import dtmap

            return dtmap.available_addons(self.workspace.topdir)
        except (AttributeError, ImportError, OSError):
            return None

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        available = self._boards()
        parser.add_argument(
            "--board",
            required=True,
            metavar="BOARD",
            choices=available,
            help="Board to build for"
            + (f" ({', '.join(available)})" if available else ""),
        )
        parser.add_argument(
            "--variant",
            default="normal",
            choices=["normal", "prf", "mfg"],
            help="Firmware variant (default: normal)",
        )
        addons = self._addons()
        parser.add_argument(
            "--addon",
            action="append",
            default=[],
            metavar="ADDON",
            choices=addons,
            help="Add-on plugged into the board, can be repeated"
            + (f" ({', '.join(addons)})" if addons else ""),
        )
        parser.add_argument(
            "--allow-module-changes",
            action="store_true",
            help="Build from the modules as they are: a module with changes, "
            "or that is not at the revision of the manifest, otherwise stops "
            "the build",
        )
        parser.add_argument(
            "app",
            nargs="?",
            metavar="APP",
            help="Application to build, a directory such as "
            "samples/hello_world (default: the firmware, pebble)",
        )
        parser.add_argument(
            "-G",
            "--generator",
            default="Ninja",
            help="CMake generator (default: Ninja)",
        )
        return parser

    def do_run(self, args, unknown):
        build = self.build_dir(configured=False)
        if os.path.exists(build.join("menuconfig.conf")):
            self.wrn(
                f"applying the Kconfig changes from {build.join('menuconfig.conf')}"
            )

        return self.cmake_configure(
            build,
            args.board,
            app=args.app,
            variant=args.variant,
            generator=args.generator,
            extra=[
                "-DPBL_MODULES_ALLOW_CHANGES="
                + ("ON" if args.allow_module_changes else "OFF"),
                *unknown,
            ],
            addons=args.addon,
        )
