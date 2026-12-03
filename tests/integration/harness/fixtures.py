# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import contextlib
import os
import sys

import pytest

from harness.connections import Capability
from harness.device import DeviceConfig
from harness.device.factory import get_device
from harness.errors import HarnessError
from harness.logs import LogFile
from harness.plugin import results_dir_for

# Lines of the device log attached to a failing test's report.
REPORT_LOG_LINES = 200


SCOPES = ("function", "class", "module", "package", "session")


def dut_scope(fixture_name, config):
    """How long a launched device is shared (--dut-scope)."""
    return config.getoption("dut_scope")


def dut_scope_within(scope):
    """A dynamic scope: ``scope``, or the device's when narrower, for
    fixtures that use the device."""

    def determine(fixture_name, config):
        return min(scope, dut_scope(fixture_name, config), key=SCOPES.index)

    return determine


@pytest.fixture(scope="session")
def build(request):
    """The firmware build under test."""
    build = request.config.pbl_build
    if build is None:
        pytest.fail("no firmware build: pass --build-dir, or run 'pbl configure' first")
    return build


@pytest.fixture(scope="session")
def results_dir(request):
    """Where the device keeps its files: one per pytest-xdist worker."""
    base = results_dir_for(request.config)
    worker = os.environ.get("PYTEST_XDIST_WORKER")
    return os.path.join(base, worker) if worker else base


@pytest.fixture(scope="session")
def lab_setup(request):
    """What the tests run with (:class:`harness.lab.Setup`), from the lab
    file and the command line."""
    return request.config.pbl_setup


@contextlib.contextmanager
def _holding(locks):
    from pbl import lock

    try:
        with lock.holding(locks):
            yield
    except lock.LockError as e:
        pytest.exit(str(e), returncode=pytest.ExitCode.USAGE_ERROR)


@pytest.fixture(scope="session")
def device_locks(lab_setup):
    """Hold the device's serial ports and debug probe, against other
    sessions: what flashing it takes."""
    with _holding(lab_setup.device_locks()):
        yield


@pytest.fixture(scope="session")
def lab_locks(lab_setup, device_locks):
    """Hold the ports the setup uses, but the supply's, against other
    sessions."""
    with _holding(lab_setup.locks()):
        yield


@pytest.fixture(scope="session")
def supply(lab_setup, lab_locks):
    """The supply powering the watch (:class:`pbl.power.Supply`), if the
    setup has one: through the ``pbl power`` daemon holding it, else held
    for the session."""
    if lab_setup.supply_port is None:
        yield None
        return
    from pbl import power
    from pbl.power import daemon

    key, what = lab_setup.supply_lock()
    try:
        held = lab_setup.check_daemon() is not None
        supply = daemon.Client(key) if held else None
    except power.PowerError as e:
        raise HarnessError(str(e)) from None
    if held:
        yield supply
        return
    with _holding([(key, what)]):
        try:
            supply = power.open_supply(
                lab_setup.supply_type, lab_setup.supply_port, lab_setup.voltage_mv
            )
        except power.PowerError as e:
            raise HarnessError(str(e)) from None
        try:
            yield supply
        finally:
            supply.close()


@pytest.fixture(scope="session")
def device_object(request, build, results_dir, lab_setup, lab_locks, supply):
    """The device, not launched."""
    from harness.build import Build

    config = request.config
    device_type = config.pbl_device_type
    main_build = config.getoption("main_build")
    device = get_device(device_type)(
        DeviceConfig(
            build=build,
            results_dir=results_dir,
            base_timeout=config.getoption("base_timeout"),
            connections=config.getoption("connection"),
            serial=lab_setup.serial,
            serial_baud=lab_setup.serial_baud,
            flash_before=config.getoption("flash_before"),
            erase_fs=config.getoption("erase_fs"),
            flash_command=config.getoption("flash_command"),
            qemu_rtc=config.getoption("qemu_rtc"),
            bt_hci=lab_setup.bt_hci,
            bt_addr=config.getoption("bt_addr"),
            ble_controller=lab_setup.phone.controller if lab_setup.phone else None,
            power_supply=supply,
            main_build=Build(main_build) if main_build else None,
        )
    )
    try:
        yield device
    finally:
        device.close()


@pytest.fixture(scope=dut_scope)
def unlaunched_dut(request, device_object):
    """The device, with log files set up but not launched."""
    device_object.initialize_log_files(request.node.name)
    try:
        yield device_object
    finally:
        device_object.close()


@pytest.fixture(scope=dut_scope)
def dut(unlaunched_dut):
    """The launched device: firmware booted and connected."""
    unlaunched_dut.launch()
    return unlaunched_dut


@pytest.fixture
def test_results_dir(request):
    """This test's own results directory, a ``rerunN`` one inside it for
    each rerun."""
    path = results_dir_for(request.config, request.node.nodeid)
    reruns = getattr(request.node, "execution_count", 1) - 1
    if reruns > 0:
        path = os.path.join(path, f"rerun{reruns}")
    os.makedirs(path, exist_ok=True)
    return path


@pytest.fixture(autouse=True)
def _device_test_session(request):
    """Per-test device log, and on failure the screen and log tail in the
    report, for tests that use the device."""
    if "dut" not in request.fixturenames:
        yield
        return

    dut = request.getfixturevalue("dut")
    dut.ensure_connected()
    results = request.getfixturevalue("test_results_dir")
    dut.initialize_log_files(request.node.nodeid)
    start = dut.logs.mark()
    log_file = LogFile(os.path.join(results, "device.log"))
    dut.add_log_listener(log_file)
    try:
        yield
    finally:
        dut.remove_log_listener(log_file)
        log_file.close()

        report = getattr(request.node, "rep_call", None)
        if report is not None and report.failed:
            tail = dut.logs.records[start:][-REPORT_LOG_LINES:]
            request.node.add_report_section(
                "call", "device log", "\n".join(str(r) for r in tail)
            )
            try:
                from harness.helpers.ui import Ui

                Ui(dut).screenshot().save(os.path.join(results, "failure.png"))
            except Exception as e:  # noqa: BLE001
                request.node.add_report_section("call", "failure screenshot", str(e))


@pytest.fixture
def prompt(dut):
    """Run a prompt command on the device: ``prompt("pebble version")``."""
    if not dut.has(Capability.PROMPT):
        pytest.skip("no connection offers the prompt")
    return dut.prompt


@pytest.fixture
def ui(dut):
    """UI helpers, starting from the watchface."""
    from harness.helpers.ui import Ui

    if not (dut.has(Capability.PROMPT) or dut.has(Capability.PROTOCOL)):
        pytest.skip("no connection can drive the UI")
    ui = Ui(dut)
    ui.go_home()
    return ui


@pytest.fixture
def snapshot(request, build, test_results_dir):
    """Screenshot comparison against the board's golden images."""
    from harness.helpers.snapshot import Snapshot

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
def power(supply, dut, test_results_dir):
    """Current measurement through the supply powering the watch."""
    if supply is None:
        pytest.skip("no power supply: add one to the lab, or pass --ppk2 PORT")
    if not supply.measures:
        pytest.skip(f"a {type(supply).__name__} cannot measure current")
    from harness.helpers.power import Power

    return Power(supply, dut, test_results_dir)


@pytest.fixture
def phones(dut, lab_setup, test_results_dir):
    """Make phones: ``phones()`` is the setup's phone. A Bumble phone can
    also be another phone to the watch (``address``, ``name``) and host the
    PPoGATT service itself (``ppogatt="forward"``). They run Android, or iOS
    with ANCS and AMS (``os="ios"``). They start each test with
    no bonds, which they keep for the rest of it."""
    from harness.helpers.phone import forget_bonds, make_phone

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


@pytest.fixture(scope="session")
def main_bundle(request):
    """The normal firmware bundle given with --main-build."""
    import glob

    from harness.build import Build
    from harness.helpers.firmware import FirmwareBundle

    path = request.config.getoption("main_build")
    if path is None:
        pytest.skip("no normal firmware: pass --main-build")
    main = Build(path)
    bundles = sorted(glob.glob(main.join("normal_*.pbz")), key=os.path.getmtime)
    if not bundles:
        pytest.fail(f"no firmware bundle in {path}: run 'pbl build bundle' there")
    return FirmwareBundle(bundles[-1])


@pytest.fixture(scope="session")
def usb_target(request, build, lab_setup, device_locks, results_dir):
    """The build's USB device on the host's bus
    (:class:`harness.helpers.usb.UsbTarget`), flashed first with
    --flash-before."""
    from harness.helpers import usb as usb_helpers

    if not build.config.get("CONFIG_USB_DEVICE"):
        pytest.skip("the build has no USB device")
    try:
        import usb.backend.libusb1
    except ImportError:
        pytest.skip("pyusb is not installed")
    if usb.backend.libusb1.get_backend() is None:
        pytest.skip("libusb is not installed")

    if request.config.getoption("flash_before"):
        os.makedirs(results_dir, exist_ok=True)
        usb_helpers.flash(
            build,
            lab_setup.serial[0] if lab_setup.serial else None,
            os.path.join(results_dir, "flash.log"),
        )

    match = (
        usb_helpers.is_test_function if build.config.get("CONFIG_USB_TEST") else None
    )
    return usb_helpers.UsbTarget(
        build.config["CONFIG_USB_DEVICE_VID"],
        build.config["CONFIG_USB_DEVICE_PID"],
        match,
        lab_setup.usb,
    )


@pytest.fixture
def usb_msc(usb_target):
    """The mass storage interface (:class:`harness.helpers.msc.BulkOnly`),
    taken from the host's driver: skipped where libusb cannot."""
    import usb.core

    from harness.helpers.msc import BulkOnly

    try:
        msc = BulkOnly(usb_target.find(timeout=15.0))
    except usb.core.USBError as e:
        pytest.skip(f"the host keeps the mass storage interface ({e})")
    try:
        yield msc
    finally:
        msc.release()


@pytest.fixture
def host_disk(usb_target):
    """The disk the host makes of the device (:class:`harness.helpers.msc.HostDisk`),
    on macOS."""
    from harness.helpers.msc import HostDisk, screen_locked

    if sys.platform != "darwin":
        pytest.skip("host disk tests run on macOS")
    if screen_locked():
        pytest.skip("macOS does not mount new disks while the screen is locked")
    if usb_target.location is None:
        pytest.skip("the lab file gives no USB location for the device")
    usb_target.find(timeout=15.0)
    return HostDisk(usb_target.location)


@pytest.fixture
def usb_function(usb_target):
    """The USB test function (:class:`harness.helpers.usb.TestFunction`),
    configured, its counters cleared."""
    from harness.helpers.usb import TestFunction

    fn = TestFunction(usb_target.find(timeout=15.0))
    fn.configure()
    fn.reset_stats()
    try:
        yield fn
    finally:
        fn.release()
