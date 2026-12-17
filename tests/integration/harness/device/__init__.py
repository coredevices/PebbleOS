# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The device under test.

A :class:`DeviceAdapter` owns the firmware's lifecycle on one kind of
device (the emulator, real hardware) and the connections to it. Each of
the connections' capabilities (prompt, logs, Pebble protocol) is served by
the first connection that has it.
"""

import contextlib
import logging
import os
import threading
import time
from abc import ABC, abstractmethod
from dataclasses import dataclass, field
from datetime import datetime

from harness import commands, connections
from harness.connections import Capability
from harness.errors import HarnessError, LinkClosed, Unsupported, WatchTimeout
from harness.lab import VIRTUAL
from harness.logs import Dehasher, LogBuffer, LogFile

logger = logging.getLogger(__name__)

QUIESCE_SEND_S = 0.5
# The console listens again once the firmware's timer fires.
QUIESCE_MARGIN_S = 2.0


@dataclass
class DeviceConfig:
    build: object
    results_dir: str
    base_timeout: float = 60.0
    connections: list = field(default_factory=list)
    serial: list = field(default_factory=list)
    serial_baud: int = None
    flash_before: bool = False
    erase_fs: bool = False
    flash_command: str = None
    qemu_rtc: str = None
    bt_hci: str = None
    bt_addr: str = None
    ble_controller: str = None
    power_supply: object = None
    main_build: object = None
    #: The test session's hooks (:mod:`harness.hooks`).
    hook: object = None


class DeviceAdapter(ABC):
    type = None

    def __init__(self, config):
        self.config = config
        self.build = config.build
        self.logs = LogBuffer()
        self.connections = []
        self._dehasher = Dehasher(
            self.build.loghash_dict,
            *(b.loghash_dict for b in [config.main_build] if b is not None),
        )
        #: The Bumble transport of the controller the harness talks to the
        #: watch's Bluetooth with, if any.
        self.ble_controller = config.ble_controller
        self._virtual_link = None
        self._log_file = None
        self._launched = False
        self._log_listeners = [self.logs]
        self._log_lock = threading.Lock()

    # --- lifecycle ----------------------------------------------------------

    def launch(self):
        """Boot the firmware and connect to it."""
        self.close()
        os.makedirs(self.config.results_dir, exist_ok=True)
        # One session log, across the launches of a session.
        self._log_file = LogFile(
            os.path.join(self.config.results_dir, "device.log"), append=self._launched
        )
        self._launched = True
        self.add_log_listener(self._log_file)
        self._device_launch()
        self.connect()
        self.wait_ready()
        if self.config.erase_fs:
            self._clear_timezone()

    def close(self):
        self.disconnect()
        self._close_device()
        if self._log_file is not None:
            self.remove_log_listener(self._log_file)
            self._log_file.close()
            self._log_file = None

    def add_log_listener(self, listener):
        """Call ``listener(record)`` for every log record, across reconnects."""
        with self._log_lock:
            self._log_listeners.append(listener)

    def remove_log_listener(self, listener):
        with self._log_lock:
            if listener in self._log_listeners:
                self._log_listeners.remove(listener)

    def _on_log(self, record):
        with self._log_lock:
            listeners = list(self._log_listeners)
        for listener in listeners:
            listener(record)

    def connect(self):
        specs = self.config.connections or self.default_connections()
        if not specs:
            raise HarnessError(
                f"no connection to the {self.type} device: pass --device-serial or --connection"
            )
        # Capabilities are served in the given order; some connections need
        # the others to be up first to open.
        created = [connections.create(spec, self._dehasher) for spec in specs]
        self.connections = list(created)
        opened = []
        try:
            for connection in sorted(created, key=lambda c: c.opens_last):
                connection.device = self
                connection.add_log_listener(self._on_log)
                connection.open(self.config.base_timeout)
                opened.append(connection)
        except BaseException:
            for connection in opened:
                connection.close()
            self.connections = []
            raise

    def disconnect(self):
        while self.connections:
            self.connections.pop().close()

    @contextlib.contextmanager
    def quiesce(self, seconds):
        """Have the firmware stop listening on its console for ``seconds``
        (so it can sleep as it would unplugged) and drop every connection
        meanwhile; reconnect once it listens again."""
        # A session can't close once nothing is listening.
        for connection in self.connections:
            connection.end_protocol_session()
        self._connection(Capability.PROMPT).prompt_no_reply(
            self.command("rx_disable", seconds=int(seconds))
        )
        until = time.monotonic() + seconds
        # Let the command go out before the port closes.
        time.sleep(QUIESCE_SEND_S)
        self.disconnect()
        try:
            yield until
        finally:
            time.sleep(max(until - time.monotonic(), 0) + QUIESCE_MARGIN_S)
            self.connect()
            self.wait_ready()

    def _start_bluetooth(self):
        """Get the H4 controller the build's CONFIG_NIMBLE_HCI_DRIVER needs: the
        given one (a serial port, or what the device takes for one), or
        Bumble's software controllers ('virtual'), whose other end is the
        harness's. Returns the given one, the TCP port of the virtual one,
        or None without CONFIG_NIMBLE_HCI_DRIVER."""
        hci_uart = bool(self.build.config.get("CONFIG_BT_HCI_UART"))
        controller = self.config.bt_hci
        if hci_uart and not controller:
            raise HarnessError(
                "the build uses CONFIG_NIMBLE_HCI_DRIVER: its Bluetooth needs a controller"
            )
        if controller and not hci_uart:
            raise HarnessError("--bt-hci needs a build with CONFIG_NIMBLE_HCI_DRIVER=y")
        if controller != VIRTUAL:
            return controller
        from harness.ble.virtual import WATCH_ADDRESS, VirtualLink

        # A given address is the watch's identity: no public one to prefer.
        self._virtual_link = VirtualLink(
            os.path.join(self.config.results_dir, "bt-link.log"),
            watch_address=None if self.config.bt_addr else WATCH_ADDRESS,
        )
        self._virtual_link.start()
        self.ble_controller = self._virtual_link.host_controller
        return self._virtual_link.watch_port

    def _bt_addr(self, option):
        """The random static address the watch is launched with, checked, or
        None. ``option`` is the build's option that reads it."""
        if not self.config.bt_addr:
            return None
        if not self.build.config.get(option):
            raise HarnessError(f"--bt-addr needs a build with {option}=y")
        from pbl.emulator import bt_static_address

        try:
            return bt_static_address(self.config.bt_addr)
        except ValueError as e:
            raise HarnessError(f"--bt-addr: {e}") from None

    def _power_cycle_bluetooth(self):
        """Reset the virtual controller with the watch, as a watch's own
        controller would be."""
        if self._virtual_link is not None:
            self._virtual_link.power_cycle_watch()

    def _stop_bluetooth(self):
        if self._virtual_link is not None:
            self._virtual_link.stop()
            self._virtual_link = None

    def boot_recovery(self):
        """Boot PRF again, e.g. after a test installed the normal firmware."""
        raise Unsupported(f"the {self.type} device cannot boot PRF again")

    def wipe(self):
        """Erase the watch's filesystem and boot it afresh: no bondings,
        default settings, no apps or data."""
        raise Unsupported(f"the {self.type} device cannot be wiped")

    def confirm_pairing(self):
        """Accept a pairing request shown on the device."""
        hook = self.config.hook
        if hook is None or not hook.pytest_pbl_confirm_pairing(device=self):
            logger.warning("confirm the pairing on the device")

    def reset(self):
        """Restart the firmware, and wait until it answers again."""
        if not self._hard_reset():
            try:
                self.prompt(self.command("reset"), timeout=2)
            except (WatchTimeout, LinkClosed):
                pass
        self.disconnect()
        self.connect()
        self.wait_ready()

    def _clear_timezone(self):
        """The timezone outlives a filesystem erase; the harness phone dates
        notifications in UTC, which the watch takes for local time."""
        if not self.has(Capability.PROMPT):
            return
        try:
            self.prompt(self.command("tz_clear"))
        except Unsupported:
            pass

    def ensure_connected(self):
        """Reconnect if the firmware stopped answering on the prompt, as
        after it reset on its own: a crash then fails one test, not every
        test after it."""
        if not self.has(Capability.PROMPT):
            return
        try:
            self.prompt(self.command("version"), timeout=5)
            return
        except (OSError, HarnessError) as e:
            logger.warning("the firmware stopped answering (%s), reconnecting", e)
        self.disconnect()
        self.connect()
        self.wait_ready()

    def wait_ready(self, timeout=None):
        """Wait until the firmware answers on the prompt or the protocol."""
        timeout = timeout or self.config.base_timeout
        deadline = time.monotonic() + timeout
        last_error = None
        while time.monotonic() < deadline:
            try:
                if self.has(Capability.PROMPT):
                    self.prompt(self.command("version"), timeout=5)
                else:
                    from libpebble2.protocol.system import (
                        WatchVersion,
                        WatchVersionRequest,
                    )

                    self.protocol.send_and_read(
                        WatchVersion(data=WatchVersionRequest()),
                        WatchVersion,
                        timeout=5,
                    )
                break
            except Exception as e:  # noqa: BLE001
                last_error = e
                time.sleep(0.5)
        else:
            raise WatchTimeout(
                f"the firmware did not answer within {timeout}s ({last_error})"
            )
        if self.config.hook is not None:
            self.config.hook.pytest_pbl_device_ready(device=self)

    def initialize_log_files(self, test_name):
        header = f"==== Test {test_name} started at {datetime.now().astimezone()} ===="
        if self._log_file is not None:
            self._log_file(header)

    # --- capabilities -------------------------------------------------------

    def has(self, capability):
        return any(capability in c.capabilities for c in self.connections)

    def _connection(self, capability):
        for connection in self.connections:
            if capability in connection.capabilities:
                return connection
        raise Unsupported(
            f"no connection offers {capability.name.lower()}: "
            f"{', '.join(map(repr, self.connections)) or 'none open'}"
        )

    def command(self, name, **args):
        """Console command ``name`` (see :mod:`harness.commands`), as the
        firmware spells it."""
        return commands.command(self.build, name, **args)

    def prompt(self, command, timeout=20):
        """Run a prompt command, returning its response lines."""
        return self._connection(Capability.PROMPT).prompt(command, timeout)

    @property
    def protocol(self):
        """The libpebble2 connection to the firmware."""
        return self._connection(Capability.PROTOCOL).protocol

    def set_phone_platform(self, platform):
        """Make the harness's own Pebble protocol sessions, which the watch
        takes for a phone app's, say they run on ``platform`` (a phone OS of
        :mod:`harness.connections`)."""
        for connection in self.connections:
            if Capability.PROTOCOL in connection.capabilities:
                connection.set_platform(platform)

    def set_phone_settings_sync(self, enabled):
        """Make the harness's own Pebble protocol sessions say the phone app
        supports settings sync, or not. The test then answers the watch's
        settings write-backs itself."""
        for connection in self.connections:
            connection.settings_sync = enabled
        self.protocol.set_settings_sync(enabled)

    def wait_for_log(self, pattern, timeout=None, since=0):
        """The first log record matching ``pattern`` after mark ``since``."""
        self._connection(Capability.LOGS)
        return self.logs.wait_for(pattern, timeout or self.config.base_timeout, since)

    # --- what the device itself offers --------------------------------------

    @abstractmethod
    def default_connections(self):
        """``SCHEME:ADDRESS`` connections to use when none are given."""

    @abstractmethod
    def _device_launch(self):
        pass

    @abstractmethod
    def _close_device(self):
        pass

    def _hard_reset(self):
        """Reset without the firmware's help; False when not possible."""
        return False

    def set_battery(self, percent, charging=False):
        """Have the battery report ``percent``, with a charger or not."""
        raise Unsupported(f"the {self.type} device has no battery to set")

    def set_heart_rate(self, bpm, quality):
        """Have the heart rate sensor see ``bpm`` with signal ``quality`` (-1 is off wrist)."""
        raise Unsupported(f"the {self.type} device has no heart rate to set")

    def screenshot(self):
        """The display as a PIL image, when the device can capture it."""

    def tap(self, x, y):
        return False
