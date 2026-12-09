# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import sys

from pbl import emulator
from pbl.command import PblCommand, global_options

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from feeds import Watch, builtin_feeds


class Feed(PblCommand):
    group = "device"

    def __init__(self):
        super().__init__(
            "feed",
            "Feed simulated phone data to the emulator",
            "Write into the emulator 'pbl run' is running what the phone app "
            "would, so features that depend on the phone can be exercised "
            "without one.",
        )
        self.feeds = builtin_feeds()

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        parser.add_argument(
            "--host",
            default=f"127.0.0.1:{emulator.CONSOLE_PORT}",
            help="host:port of the emulator's console (default: %(default)s)",
        )
        feeds = parser.add_subparsers(dest="feed", metavar="FEED", required=True)
        for f in self.feeds.values():
            subparser = feeds.add_parser(
                f.name,
                help=f.help,
                description=f.description or f.help,
                parents=[global_options()],
            )
            f.add_arguments(subparser)
        return parser

    def do_run(self, args, unknown):
        emulator.running(self.build_dir())
        feed = self.feeds[args.feed]

        if self.dry_run:
            watch = Watch()
        else:
            host, _, port = args.host.rpartition(":")
            watch = Watch(emulator.connect_watch(host or "127.0.0.1", int(port)))

        try:
            feed.run(args, watch, self.inf)
        except ValueError as e:
            self.parser.error(str(e))
