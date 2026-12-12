# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import tempfile

import yaml

from .core import Runner, RunnerCaps, RunnerError, port_in_use

GDB_PORT = 2331


def _support_file(board_dir):
    return os.path.join(board_dir, "support", "jlink.yml")


class JLinkRunner(Runner):
    name = "jlink"
    lab_ports = ("probe",)

    @classmethod
    def capabilities(cls):
        return RunnerCaps(commands={"flash", "debug", "debugserver"})

    @classmethod
    def supports(cls, cfg):
        return os.path.exists(_support_file(cfg.board_dir))

    def locks(self, command):
        # 'pbl debug' attaches to a running 'pbl debugserver', which holds them
        if command == "debug" and port_in_use(self.gdb_port(GDB_PORT)):
            return []
        return super().locks(command)

    def _support(self):
        with open(_support_file(self.cfg.board_dir)) as f:
            support = yaml.safe_load(f) or {}
        if not support.get("device"):
            raise RunnerError("the board's support/jlink.yml names no device")
        return support

    def _target_args(self):
        support = self._support()
        return [
            "-device", support["device"],
            "-if", support.get("interface", "SWD"),
            "-speed", str(support.get("speed", 4000)),
        ]  # fmt: skip

    def _flash(self):
        files = self.cfg.flash_files or (self.cfg.hex_file,)
        script = "".join(f"loadfile {f}\n" for f in files) + "r\ng\nqc\n"
        argv = ["JLinkExe", *self._target_args()]
        if self.cfg.probe:
            argv += ["-USB", self.cfg.probe]
        # Without -NoGui an unknown device opens a dialog and the command waits
        argv += ["-NoGui", "1", "-ExitOnError", "1", "-AutoConnect", "1"]
        if self.cfg.dry_run:
            print("[dry-run] " + self.quote(*argv, "-CommandFile", "<script>"))
            print(script, end="")
            return 0
        with tempfile.NamedTemporaryFile("w", suffix=".jlink", delete=False) as f:
            f.write(script)
        try:
            status = self.run_program([*argv, "-CommandFile", f.name])
        finally:
            os.unlink(f.name)
        if status != 0:
            raise RunnerError(f"JLinkExe failed with exit status {status}")
        return 0

    def _server(self, port):
        argv = ["JLinkGDBServer", *self._target_args(), "-port", str(port), "-nogui"]
        if self.cfg.probe:
            argv += ["-select", f"USB={self.cfg.probe}"]
        return argv

    def do_run(self, command):
        if command == "flash":
            return self._flash()
        port = self.gdb_port(GDB_PORT)
        if command == "debug":
            return self.run_server_and_gdb(self._server(port), port)
        return self.run_program(self._server(port))
