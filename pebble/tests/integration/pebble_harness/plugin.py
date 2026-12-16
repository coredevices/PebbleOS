# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""pytest plugin for the application's tests: its fixtures, and what the
harness does differently with it (see :mod:`harness.hooks`)."""

import logging
import os
import time

import pytest
from harness.connections import Capability
from harness.errors import PromptError, Unsupported

logger = logging.getLogger(__name__)

# The dialog a watch booting on a charger raises, and how long it may take to.
CHARGING_DIALOG = "Battery Status"
CHARGING_DIALOG_S = 5.0
CHARGING_POLL_S = 0.25


def _is_plugged(device):
    try:
        lines = device.prompt("pebble battery status")
    except (PromptError, Unsupported):
        return False
    return any(line.strip() == "plugged: YES" for line in lines)


# The order the areas run in. Tests leave state behind, e.g. the launcher's
# selection, that those of the areas after them do not expect.
AREAS = ("system", "ui", "notifications", "voice", "bluetooth", "power", "prf")


def pytest_collection_modifyitems(items):
    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

    def area(item):
        path = os.path.relpath(str(item.path), root)
        top = path.split(os.sep)[0]
        return AREAS.index(top) if top in AREAS else -1

    items.sort(key=area)


@pytest.hookimpl
def pytest_pbl_device_ready(device):
    """A watch charging from the harness' cable, as one whose console is its
    USB port, raises the charging dialog as it boots. Its animation keeps the
    screen changing and the CPU busy, so it is closed as a user would."""
    if device.type != "hardware":
        return
    if not device.has(Capability.PROMPT) or not _is_plugged(device):
        return
    from pebble_harness.ui import Button, Ui

    ui = Ui(device)
    deadline = time.monotonic() + CHARGING_DIALOG_S
    while time.monotonic() < deadline:
        if CHARGING_DIALOG in ui.modal_stack():
            ui.press(Button.BACK)
            logger.info("closed the charging dialog")
            return
        time.sleep(CHARGING_POLL_S)


@pytest.hookimpl
def pytest_pbl_confirm_pairing(device):
    """Accept a pairing request shown on the watch (Up)."""
    if not device.has(Capability.PROMPT):
        logger.warning("confirm the pairing on the watch: press Up")
        return True
    from pebble_harness.pairing import CONFIRM, WatchPairing

    pairing = WatchPairing(device)
    pairing.wait(CONFIRM)
    pairing.confirm()
    return True


@pytest.hookimpl
def pytest_pbl_device_failure(device, results_dir):
    from pebble_harness.ui import Ui

    Ui(device).screenshot().save(os.path.join(results_dir, "failure.png"))


@pytest.fixture
def ui(dut):
    """UI helpers, starting from the watchface."""
    from pebble_harness.ui import Ui

    if not (dut.has(Capability.PROMPT) or dut.has(Capability.PROTOCOL)):
        pytest.skip("no connection can drive the UI")
    ui = Ui(dut)
    ui.go_home()
    return ui


@pytest.fixture
def snapshot(request, build, test_results_dir):
    """Screenshot comparison against the board's golden images."""
    from pebble_harness.snapshot import Snapshot

    module = os.path.splitext(os.path.basename(request.node.path))[0]
    golden_dir = os.path.join(os.path.dirname(os.path.dirname(__file__)), "golden")
    return Snapshot(
        golden_dir,
        build.board,
        build.platform,
        module,
        test_results_dir,
        update=request.config.getoption("update_golden"),
    )


@pytest.fixture
def phones(dut, lab_setup, test_results_dir):
    """Make phones: ``phones()`` is the setup's phone. A Bumble phone can
    also be another phone to the watch (``address``, ``name``) and host the
    PPoGATT service itself (``ppogatt="forward"``). They run Android, or iOS
    with ANCS and AMS (``os="ios"``). They start each test with
    no bonds, which they keep for the rest of it."""
    from pebble_harness.phone import forget_bonds, make_phone

    reason = lab_setup.lacks("phone")
    if reason:
        pytest.skip(reason)
    forget_bonds(test_results_dir)
    made = []

    def make(**options):
        phone = make_phone(dut, lab_setup.phone, test_results_dir, **options)
        made.append(phone)
        return phone

    try:
        yield make
    finally:
        for phone in made:
            phone.disconnect()


def _firmware_bundle(path, kind):
    import glob

    from harness.build import Build

    from pebble_harness.firmware import FirmwareBundle

    build = Build(path)
    bundles = sorted(glob.glob(build.join(f"{kind}_*.pbz")), key=os.path.getmtime)
    if not bundles:
        pytest.fail(f"no {kind} bundle in {path}: run 'pbl build bundle' there")
    bundle = FirmwareBundle(bundles[-1])
    assert bundle.firmware_type == kind
    return bundle


@pytest.fixture(scope="session")
def main_bundle(request):
    """The normal firmware bundle given with --main-build."""
    path = request.config.getoption("main_build")
    if path is None:
        pytest.skip("no normal firmware: pass --main-build")
    return _firmware_bundle(path, "normal")


@pytest.fixture(scope="session")
def prf_bundle(request):
    """The recovery firmware bundle given with --prf-build."""
    path = request.config.getoption("prf_build")
    if path is None:
        pytest.skip("no recovery firmware: pass --prf-build")
    return _firmware_bundle(path, "recovery")
