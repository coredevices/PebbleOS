# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))

from pbl.runners.core import RunnerConfig, RunnerError
from pbl.runners.probe_rs import ProbeRsRunner


class TestProbeRsFlash(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        os.mkdir(os.path.join(self.temp.name, "support"))
        with open(os.path.join(self.temp.name, "support", "probe-rs.yml"), "w") as f:
            f.write("chip: CHIP\n")

    def flash(self, status=0, **cfg):
        runner = ProbeRsRunner(RunnerConfig(board_dir=self.temp.name, **cfg))
        with mock.patch.object(runner, "run_program", return_value=status) as run:
            runner.do_run("flash")
        return [call.args[0] for call in run.call_args_list]

    def test_downloads_the_image_then_resets(self):
        self.assertEqual(
            self.flash(hex_file="app.hex", probe="1234:5678"),
            [
                ["probe-rs", "download", "--chip", "CHIP", "--probe", "1234:5678",
                 "--binary-format", "hex", "app.hex"],
                ["probe-rs", "reset", "--chip", "CHIP", "--probe", "1234:5678"],
            ],
        )  # fmt: skip

    def test_downloads_every_flash_file(self):
        calls = self.flash(hex_file="app.hex", flash_files=("a.hex", "b.hex"))
        self.assertEqual([call[-1] for call in calls[:-1]], ["a.hex", "b.hex"])
        self.assertEqual(calls[-1][:2], ["probe-rs", "reset"])

    def test_reports_a_failed_download(self):
        with self.assertRaisesRegex(RunnerError, "exit status 1"):
            self.flash(status=1, hex_file="app.hex")


if __name__ == "__main__":
    unittest.main()
