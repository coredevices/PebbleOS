# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""pytest plugin: options, test classification and reporting."""

import os
import re

import pytest
from pbl.lab import default_path as default_lab_path

from harness import lab as labs
from harness.build import FIRMWARE, Build
from harness.errors import HarnessError, Unsupported

pytest_plugins = ("harness.fixtures",)

TOPDIR = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", "..", ".."))
DEVICE_TYPES = ("qemu", "native", "hardware")

# Where a test applies; every one of them given must match the device.
SCOPE_MARKERS = {
    "boards": "boards(*names): only on these boards (e.g. obelix, qemu_pebble/m33)",
    "platforms": "platforms(*names): only on these platforms (emery, flint, gabbro)",
    "device_types": "device_types(*types): only on these device types (qemu, native, hardware)",
    "requires_config": "requires_config(*symbols): only when these Kconfig symbols are set",
    "application": "application(path): only on builds of this application, as its "
    "directory in the tree (e.g. a sample's); unmarked tests are for the firmware",
    "variants": "variants(*names): only on these firmware variants (normal, prf); "
    "unmarked tests are for normal",
    "integration_boards": "integration_boards(*names): with --integration, only on "
    "these boards (board or board@revision); with none, never",
}


# What tests need of the setup, by the fixtures they use.
FIXTURE_NEEDS = {
    "phones": "phone",
    "power": "power",
}


def pytest_addhooks(pluginmanager):
    from harness import hooks

    pluginmanager.add_hookspecs(hooks)


def pytest_addoption(parser):
    group = parser.getgroup("PebbleOS integration")
    group.addoption(
        "--lab",
        metavar="PATH",
        default=default_lab_path(),
        help="Lab file: the hardware wired to this host (devices, power "
        "supplies, Bluetooth dongles), which the setup is taken from (default: "
        "$PBL_LAB, else ~/.config/pbl/lab.yaml); the options below override it",
    )
    group.addoption(
        "--lab-device",
        dest="lab_device",
        metavar="NAME",
        help="The lab's device to test, when several run the build",
    )
    group.addoption(
        "--phone",
        choices=labs.PHONE_TYPES,
        default=labs.PHONE_BUMBLE,
        help="What plays the phone: the harness on a Bluetooth controller "
        "(bumble), or a phone running CoreApp (coreapp, not supported yet) "
        "(default: %(default)s)",
    )
    group.addoption(
        "--build-dir",
        metavar="PATH",
        default=os.environ.get("PBL_BUILD_DIR"),
        help="Firmware build directory (default: $PBL_BUILD_DIR, else build/)",
    )
    group.addoption(
        "--board",
        help="Select tests for this board instead of the build's, e.g. to "
        "list them with --collect-only without a build",
    )
    group.addoption(
        "--integration",
        action="store_true",
        help="Run as CI does: integration_boards limits tests to those boards",
    )
    group.addoption(
        "--device-type",
        choices=DEVICE_TYPES,
        help="qemu, native or hardware (default: from the board)",
    )
    group.addoption(
        "--device-serial",
        action="append",
        default=[],
        metavar="TTY",
        help="Serial port of the watch's debug console",
    )
    group.addoption(
        "--device-serial-baud",
        type=int,
        help="Baudrate of the console (default: the build's)",
    )
    group.addoption(
        "--connection",
        action="append",
        default=[],
        metavar="SCHEME:ADDRESS",
        help="Connect with this backend instead of the device's default; may "
        "be repeated (serial:TTY[@BAUD], devconn:HOST[:PORT])",
    )
    group.addoption(
        "--flash-before",
        action="store_true",
        help="Flash the build to the watch before the tests",
    )
    group.addoption(
        "--erase-fs",
        action="store_true",
        help="Erase the watch's filesystem (bondings, settings, apps, data) "
        "and the bonding kept for PRF, and clear its timezone, before the tests",
    )
    group.addoption(
        "--flash-command",
        help="Command to flash the watch with (default: pbl run)",
    )
    group.addoption(
        "--dut-scope",
        choices=("function", "class", "module", "package", "session"),
        default="session",
        help="How long a launched device is shared between tests (default: %(default)s)",
    )
    group.addoption(
        "--base-timeout",
        type=float,
        default=60.0,
        help="Seconds to wait for the firmware to boot or answer (default: %(default)s)",
    )
    group.addoption(
        "--results-dir",
        metavar="PATH",
        help="Where logs, screenshots and measurements go (default: BUILD/itest)",
    )
    group.addoption(
        "--qemu-rtc",
        default="2026-01-01T10:00:00",
        help="The emulator's RTC at boot, for reproducible screens (default: "
        "%(default)s; 'localtime' for the host's)",
    )
    group.addoption(
        "--bt-hci",
        metavar="CONTROLLER",
        help="H4 controller for emulator and native builds with "
        "CONFIG_NIMBLE_HCI_DRIVER: 'virtual' for Bumble's software controllers, "
        "which also give the phone one (the default), 'lab' for the lab's "
        "first dongle (the phone taking its second), or the serial port of an "
        "hci_uart dongle (for QEMU, any -serial spec)",
    )
    group.addoption(
        "--bt-addr",
        metavar="ADDRESS",
        help="Random static Bluetooth address an emulator or native build "
        "uses, e.g. C0:00:00:00:00:01, to keep its identity across runs with "
        "a controller that has no address of its own (default: its "
        "controller's)",
    )
    group.addoption(
        "--ble-controller",
        metavar="TRANSPORT",
        help="Controller the phone uses: the serial port of an H4 controller, "
        "e.g. an nRF52840 dongle running Zephyr's hci_uart "
        "(/dev/cu.usbmodem1101), or a Bumble transport (default: the lab's "
        "first dongle)",
    )
    group.addoption(
        "--main-build",
        metavar="PATH",
        help="A normal firmware build, bundled ('pbl build bundle'), for tests "
        "that install it",
    )
    group.addoption(
        "--update-golden",
        action="store_true",
        help="Write screenshots as the new golden images instead of comparing",
    )
    group.addoption(
        "--ppk2",
        metavar="PORT",
        help="Power the watch from a PPK2 on PORT ('auto' to find it)",
    )
    group.addoption(
        "--voltage",
        dest="voltage_mv",
        type=int,
        metavar="MV",
        help="The voltage the supply gives the device, in millivolts "
        "(default: the device's in the lab)",
    )


@pytest.hookimpl(tryfirst=True)
def pytest_configure(config):
    for name, help in SCOPE_MARKERS.items():
        config.addinivalue_line("markers", f"{name}: {help}")

    build_dir = config.getoption("build_dir") or os.path.join(TOPDIR, "build")
    try:
        build = Build(build_dir)
    except HarnessError:
        build = None
    config.pbl_build = build

    device_type = config.getoption("device_type")
    if device_type is None and build is not None:
        if build.native:
            device_type = "native"
        else:
            device_type = "qemu" if build.emulated else "hardware"
    config.pbl_device_type = device_type

    board = config.getoption("board") or (build.board if build else None)
    config.pbl_board = board
    config.pbl_platform = build.platform if build and board == build.board else None

    try:
        config.pbl_setup = _resolve_setup(config, build, board, device_type)
    except HarnessError as e:
        raise pytest.UsageError(str(e)) from None

    if device_type == "hardware" and getattr(config.option, "numprocesses", None):
        raise pytest.UsageError("-n runs a device per worker: not on hardware")

    # Always leave a JUnit report with the rest of the results.
    if not config.option.xmlpath and not config.option.collectonly:
        config.option.xmlpath = os.path.join(results_dir_for(config), "junit.xml")


def _resolve_setup(config, build, board, device_type):
    lab_path = config.getoption("lab")
    lab = labs.load(lab_path) if lab_path else None
    setup = labs.resolve(
        build if build is not None and board == build.board else None,
        device_type,
        {
            "serial": config.getoption("device_serial"),
            "serial_baud": config.getoption("device_serial_baud"),
            "ppk2": config.getoption("ppk2"),
            "voltage_mv": config.getoption("voltage_mv"),
            "bt_hci": config.getoption("bt_hci"),
            "ble_controller": config.getoption("ble_controller"),
            "device": config.getoption("lab_device"),
            "phone": config.getoption("phone"),
        },
        lab,
    )
    if device_type == "hardware":
        setup.check_daemon()
    return setup


def _marker_args(item, name):
    return {arg for mark in item.iter_markers(name) for arg in mark.args}


def _applies(item, config):
    """Why ``item`` does not apply to the device under test, or None."""
    board, platform = config.pbl_board, config.pbl_platform
    device_type, build = config.pbl_device_type, config.pbl_build

    boards = _marker_args(item, "boards")
    if boards and board and board not in boards:
        return f"board {board} not in {sorted(boards)}"
    platforms = _marker_args(item, "platforms")
    if platforms and platform and platform not in platforms:
        return f"platform {platform} not in {sorted(platforms)}"
    types = _marker_args(item, "device_types")
    if types and device_type and device_type not in types:
        return f"device type {device_type} not in {sorted(types)}"
    if build is not None and board == build.board:
        applications = _marker_args(item, "application") or {FIRMWARE}
        if build.application not in applications:
            return f"application {build.application} not in {sorted(applications)}"
        variants = _marker_args(item, "variants") or {"normal"}
        if build.variant not in variants:
            return f"variant {build.variant} not in {sorted(variants)}"
    if config.getoption("integration") and item.get_closest_marker(
        "integration_boards"
    ):
        boards = _marker_args(item, "integration_boards")
        target = (
            build.board_target if build is not None and board == build.board else None
        )
        if board not in boards and target not in boards:
            return f"integration run, board {target or board} not in {sorted(boards)}"
    symbols = _marker_args(item, "requires_config")
    if symbols and build is not None and board == build.board:
        missing = sorted(s for s in symbols if not build.config.get(s))
        if missing:
            return f"{', '.join(missing)} not set"
    return None


@pytest.hookimpl(tryfirst=True)
def pytest_collection_modifyitems(config, items):
    selected, deselected = [], []
    for item in items:
        # Declared scopes are keywords too, so -k obelix finds obelix tests.
        for name in ("boards", "platforms", "device_types"):
            item.extra_keyword_matches.update(_marker_args(item, name))
        if _applies(item, config) is not None:
            deselected.append(item)
            continue
        selected.append(item)
        for fixture, need in FIXTURE_NEEDS.items():
            if fixture in item.fixturenames:
                reason = config.pbl_setup.lacks(need)
                if reason:
                    item.add_marker(pytest.mark.skip(reason=reason))
                    break
    if deselected:
        config.hook.pytest_deselected(items=deselected)
        items[:] = selected


def pytest_report_header(config):
    build = config.pbl_build
    lines = [
        (
            f"board: {config.pbl_board or '-'}, platform: {config.pbl_platform or '-'}, "
            f"device type: {config.pbl_device_type or '-'}"
        ),
    ]
    if build is not None:
        lines.append(f"build: {build.path} ({build.variant})")
    lines.append(f"setup: {config.pbl_setup.describe()}")
    return lines


# What the setup cannot do skips the test, not fails it, whether its body or
# its fixtures find out.
@pytest.hookimpl(wrapper=True)
def pytest_runtest_setup(item):
    try:
        return (yield)
    except Unsupported as e:
        pytest.skip(str(e))


@pytest.hookimpl(wrapper=True)
def pytest_runtest_call(item):
    try:
        return (yield)
    except Unsupported as e:
        pytest.skip(str(e))


@pytest.hookimpl(wrapper=True, tryfirst=True)
def pytest_runtest_makereport(item, call):
    report = yield
    setattr(item, f"rep_{report.when}", report)
    return report


def results_dir_for(config, nodeid=None):
    base = config.getoption("results_dir")
    if base is None:
        build = config.pbl_build
        base = build.join("itest") if build else os.path.join(TOPDIR, "itest-results")
    base = os.path.abspath(base)
    if nodeid is None:
        return base
    return os.path.join(base, re.sub(r"[^\w.-]+", "_", nodeid).strip("_"))
