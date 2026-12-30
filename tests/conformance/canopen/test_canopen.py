# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import subprocess
import sys

import pytest
from conftest import BASE


def _master(sample, bus, eds, timeout):
    r = subprocess.run(
        [
            sys.executable,
            str(BASE / sample / "master.py"),
            "--interface",
            "socketcan",
            "--channel",
            bus,
            "--eds",
            str(eds),
        ],
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )
    print(r.stdout)
    return r


@pytest.mark.parametrize(
    "sample, ready, timeout",
    [
        ("samples/subsys/canopen/drive", "drive: node 6", 60),
    ],
)
def test_master(build, device, bus, sample, ready, timeout):
    exe, eds = build(sample)
    dev = device(exe)
    dev.wait_for(ready)

    r = _master(sample, bus, eds, timeout)

    assert r.returncode == 0, f"{r.stdout}{r.stderr}\ndevice:\n" + "\n".join(dev.log)
    assert "done" in r.stdout
