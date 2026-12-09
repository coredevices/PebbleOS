# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import sys

from pbl.command import PblCommand


class ITest(PblCommand):
    group = "build"

    def __init__(self):
        super().__init__(
            "itest",
            "Run the integration tests",
            "Run the pytest integration tests of every integration test root "
            "(tests/integration first, which has the harness) against the build, "
            "on the emulator or a real device. Anything this command does not "
            "recognize is passed straight to pytest, e.g. --device-serial TTY, "
            "--integration, -k settings or a test file in a root.",
            accepts_unknown_args=True,
        )

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        parser.add_argument(
            "--no-build",
            action="store_true",
            help="Use the emulator's flash images or the native program as they "
            "are instead of building them",
        )
        return parser

    def do_run(self, args, unknown):
        build = self.build_dir()
        if build.config.CONFIG_SOC_QEMU_PEBBLE and not args.no_build:
            self.cmake_build(
                build, "qemu_image_micro", "qemu_image_spi", msg="QEMU images failed"
            )
        elif build.config.CONFIG_SOC_POSIX and not args.no_build:
            self.cmake_build(build, msg="Build failed")

        roots = self.workspace.test_roots("integration")
        harness = roots[0]
        env = dict(os.environ)
        env["PYTHONPATH"] = os.pathsep.join(
            p for p in (*roots, env.get("PYTHONPATH")) if p
        )
        # A root's conftest.py loads its plugins, which pytest only takes from
        # the paths it is given: every root unless tests in one are selected.
        selected = any(_in_roots(arg, roots) for arg in unknown)
        lab_args = []
        if getattr(args, "lab", None):
            lab_args.append(f"--lab={args.lab}")
        if getattr(args, "device", None):
            lab_args.append(f"--lab-device={args.device}")
        return self.run_cmd(
            [
                sys.executable,
                "-m",
                "pytest",
                "-c",
                os.path.join(harness, "pytest.ini"),
                "--rootdir",
                self.topdir,
                "-p",
                "harness.plugin",
                f"--build-dir={build}",
                *lab_args,
                *unknown,
                *([] if selected else roots),
            ],
            env=env,
        )


def _in_roots(arg, roots):
    """Whether ``arg`` names tests in one of ``roots``: a path, or a node ID."""
    if arg.startswith("-"):
        return False
    path = os.path.abspath(arg.split("::")[0])
    return any(path == root or path.startswith(root + os.sep) for root in roots)
