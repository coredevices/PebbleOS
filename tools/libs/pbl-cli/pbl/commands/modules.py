# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import argparse
import sys

from pbl.command import PblCommand


class Modules(PblCommand):
    group = "build"

    def __init__(self):
        super().__init__(
            "modules",
            "Fetch and inspect the modules of the workspace",
            "The modules are the repositories the workspace's manifest "
            "lists, each at the revision it names. Builds fetch the ones "
            "they select; this shows them and fetches them ahead of time. "
            "It runs the tool of PebbleOS that manages them, "
            "tools/modules.py, on the workspace: 'pbl modules -- --help' "
            "shows what it takes.",
        )

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        parser.add_argument(
            "args",
            nargs=argparse.REMAINDER,
            metavar="ARGS",
            help="What to do: status [--json], update [MODULE ...] [--all] "
            "[--force], or fetch [MODULE ...] [--all]",
        )
        return parser

    def do_run(self, args, unknown):
        rest = [arg for arg in args.args if arg != "--"]
        return self.run_cmd(
            [
                sys.executable,
                self.script("tools", "modules.py"),
                "--workspace",
                self.workspace.root,
                *rest,
            ]
        )
