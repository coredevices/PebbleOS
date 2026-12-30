# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

from pbl.command import PblCommand


class Bundle(PblCommand):
    group = "build"

    def __init__(self):
        super().__init__("bundle", "Package the firmware into a .pbz bundle")

    def do_add_parser(self, parser_adder):
        return self.add_subparser(parser_adder)

    def do_run(self, args, unknown):
        return self.cmake_build(self.build_dir(), "bundle")
