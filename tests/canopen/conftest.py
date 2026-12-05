# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import subprocess
import threading
from pathlib import Path

import pytest

IFNAME = "vcan0"

BASE = Path(__file__).resolve().parents[2]


def pytest_addoption(parser):
    parser.addoption(
        "--build-dir",
        default=os.environ.get("CANOPEN_TEST_BUILD", "/tmp/canopen-test"),
    )


def _sh(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if check and r.returncode != 0:
        pytest.fail(f"{' '.join(cmd)} failed:\n{r.stdout}{r.stderr}", pytrace=False)
    return r


@pytest.fixture(scope="session")
def bus():
    """A virtual CAN interface, which needs the vcan module of the host kernel."""
    r = _sh("ip", "link", "add", "dev", IFNAME, "type", "vcan", check=False)
    if r.returncode != 0 and "File exists" not in r.stderr:
        pytest.fail(
            f"cannot add {IFNAME}, is the vcan module of the host kernel loaded?\n{r.stderr}",
            pytrace=False,
        )
    _sh("ip", "link", "set", IFNAME, "up")
    yield IFNAME
    _sh("ip", "link", "del", IFNAME, check=False)


@pytest.fixture(scope="session")
def build(pytestconfig):
    """Builds a sample for native, once: its executable and its EDS."""
    root = Path(pytestconfig.getoption("--build-dir"))
    built = {}

    def _build(sample):
        if sample not in built:
            out = root / sample.replace("/", "_")
            _sh(
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(BASE / sample),
                "-B",
                str(out),
                "-DBOARD=native",
            )
            _sh("ninja", "-C", str(out))
            built[sample] = (out / "pebbleos", out / "canopen" / "od.eds")
        return built[sample]

    return _build


class Device:
    """A native build on the CAN interface, its console kept."""

    def __init__(self, exe, ifname):
        self._cond = threading.Condition()
        self.log = []
        self.proc = subprocess.Popen(
            [str(exe), "-n", ifname],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            cwd=exe.parent,
        )
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.proc.stdout:
            with self._cond:
                self.log.append(line.rstrip("\n"))
                self._cond.notify_all()

    def wait_for(self, text, timeout=10):
        with self._cond:
            if not self._cond.wait_for(
                lambda: any(text in l for l in self.log), timeout
            ):
                pytest.fail(
                    f"no '{text}' from the device:\n" + "\n".join(self.log),
                    pytrace=False,
                )

    def stop(self):
        self.proc.terminate()
        self.proc.wait(5)


@pytest.fixture
def device(bus):
    devices = []

    def _start(exe):
        dev = Device(exe, bus)
        devices.append(dev)
        return dev

    yield _start
    for dev in devices:
        dev.stop()
