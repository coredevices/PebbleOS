# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Builds projects with an app SDK, as a developer would, and checks what
comes out. They need an SDK (`pbl sdk`), the firmware's list of exported
functions and the compilers of the ABIs on PATH, so they are skipped unless
told where the first two are:

    pytest pebble/tests/sdk --sdk build-sdk/sdk-core/pebble \
        --api build-sdk/emery/pebble/pebble_api.json
"""

import json
import os
import re
import shutil
import subprocess
from pathlib import Path

import pytest

HERE = Path(__file__).parent
REPO = HERE.parents[2]
FIXTURES = HERE / "fixtures"


def pytest_addoption(parser):
    parser.addoption(
        "--sdk",
        default=os.environ.get("PEBBLE_SDK"),
        help="The app SDK to build with: the directory with its platforms",
    )
    parser.addoption(
        "--api",
        default=os.environ.get("PEBBLE_API"),
        help="pebble_api.json of the firmware build the SDK is from",
    )


@pytest.fixture(scope="session")
def sdk(request):
    path = request.config.getoption("--sdk")
    if not path:
        pytest.skip("no app SDK: pass --sdk")
    return Path(path).resolve()


@pytest.fixture(scope="session")
def functions(request):
    """The names of the firmware's table of functions, in its order.

    A function that supersedes another one is in the table as name__revN:
    it is given the plain name here, which is what an app calls it by, and
    the ones it supersedes are not.
    """
    path = request.config.getoption("--api")
    if not path:
        pytest.skip("no list of exported functions: pass --api")
    with open(path) as f:
        names = [function["name"] for function in json.load(f)["functions"]]
    newest = {}
    for index, name in enumerate(names):
        newest[re.sub(r"__rev\d+$", "", name)] = index
    return [
        plain if newest[plain] == index else f"{plain}__superseded"
        for index, plain in enumerate(re.sub(r"__rev\d+$", "", n) for n in names)
    ]


@pytest.fixture(scope="session")
def rv32run(tmp_path_factory):
    """The emulator, with the loader of the firmware."""
    exe = tmp_path_factory.mktemp("rv32run") / "rv32run"
    subprocess.run(
        [
            os.environ.get("CC", "cc"),
            "-std=c2x",
            "-O1",
            f"-I{REPO / 'include'}",
            f"-I{REPO / 'pebble' / 'include'}",
            "-DCONFIG_LOADER_LOG_LEVEL=0",
            "-o",
            exe,
            HERE / "rv32run" / "rv32run.c",
            REPO / "subsys" / "loader" / "loader.c",
        ],
        check=True,
    )
    return exe


class Build:
    def __init__(self, sdk, root):
        self.sdk = sdk
        self.root = root

    def project(self, name):
        """A copy of a fixture project, to build in."""
        path = self.root / name
        if not path.exists():
            shutil.copytree(FIXTURES / name, path)
        return path

    def run(self, name, *args, check=True):
        """Configure and build a fixture project for rv32imc as well.
        Returns its build directory and what the build printed."""
        source = self.project(name)
        build = source / "build"
        env = dict(os.environ, PEBBLE_SDK=str(self.sdk))
        output = ""
        for command in (
            ["cmake", "-S", source, "-B", build, "-G", "Ninja"]
            + ["-DPEBBLE_ABIS=rv32imc", *args],
            ["cmake", "--build", build],
        ):
            result = subprocess.run(
                command,
                check=False,
                env=env,
                stdout=subprocess.PIPE,
                stderr=subprocess.STDOUT,
                text=True,
            )
            output += result.stdout
            if result.returncode:
                if check:
                    pytest.fail(f"{name} does not build:\n{output}")
                return None, output
        return build, output


@pytest.fixture(scope="session")
def build(sdk, tmp_path_factory):
    return Build(sdk, tmp_path_factory.mktemp("projects"))
