# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""An app built with the app SDK, sent by the phone: the watch takes the
binary compiled for its ABI, loads it and runs it."""

import re
import time

import pytest
from pebble_harness.apps import install_app

pytestmark = pytest.mark.integration_boards("qemu_pebble/m33", "qemu_pebble/rv32")

APP_START_S = 20.0
APP_RUNS_S = 2.0


def _active_app(prompt):
    for line in prompt("pebble app active"):
        if m := re.match(r"app name: (.*)", line):
            return m.group(1)
    return None


def _other_abi(app_bundle, abi):
    for binary in app_bundle.binaries:
        if binary["platform"]["abi"] != abi:
            return binary["platform"]["abi"]
    return None


def test_app_install(build, dut, prompt, phone, app_bundle, tmp_path):
    abi = build.config.get("CONFIG_PLATFORM_ABI")
    pbw = app_bundle.make_pbw(abi, build.platform, tmp_path / "app.pbw")
    if pbw is None:
        pytest.skip(f"the app has no binary for {abi}")

    since = dut.logs.mark()
    install_app(phone.pebble, pbw)

    # What the fixture logs before its event loop, out of pointers in its
    # data: it was loaded where it runs and called the firmware
    dut.wait_for_log(r"one:3 two", APP_START_S, since)
    dut.wait_for_log(r"Drew text [1-9][0-9]* x [1-9]", APP_START_S, since)
    deadline = time.monotonic() + APP_START_S
    while _active_app(prompt) != app_bundle.name:
        assert time.monotonic() < deadline, f"running {_active_app(prompt)!r}"
    # It stays: a binary that cannot run is closed as soon as it starts
    time.sleep(APP_RUNS_S)
    assert _active_app(prompt) == app_bundle.name


def test_app_of_another_abi_is_refused(build, dut, prompt, phone, app_bundle, tmp_path):
    """A binary compiled for another processor is not started."""
    abi = build.config.get("CONFIG_PLATFORM_ABI")
    other = _other_abi(app_bundle, abi)
    if other is None:
        pytest.skip(f"the app only has binaries for {abi}")
    pbw = app_bundle.make_pbw(other, build.platform, tmp_path / "app.pbw")

    since = dut.logs.mark()
    install_app(phone.pebble, pbw)

    dut.wait_for_log(r"App is built for ABI", APP_START_S, since)
    assert _active_app(prompt) != app_bundle.name
