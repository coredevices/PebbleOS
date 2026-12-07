# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""A lab: the hardware wired to this host.

A lab file (YAML) describes the wiring only: devices (board, debug serial
port, debug probe, the supply powering them), power supplies and Bluetooth
dongles. Commands that reach a device take its ports from the lab when none
are given on the command line, and the integration tests take their setup
from it.
"""

import dataclasses
import os

from pbl import power

ENV = "PBL_LAB"
LEGACY_ENV = "PBL_ITEST_LAB"


class LabError(Exception):
    pass


def board_matches(board, board_target):
    """Whether a lab's ``board`` covers ``board_target``: the board with its
    revision, or any revision when the lab gives none, for any of its cores."""
    if board == board_target:
        return True
    target = board_target.partition("/")[0]
    if "@" in board:
        return board == target
    return board == target.partition("@")[0]


@dataclasses.dataclass
class Device:
    name: str
    board: str
    serial: str = None
    probe: str = None
    supply: str = None
    #: The voltage the supply gives the device, in millivolts: required
    #: with a supply.
    voltage: int = None
    #: Where the board's own USB device sits on the host's bus, as
    #: ``<bus>-<port>[.<port>...]``.
    usb: str = None

    def matches(self, board_target):
        return board_matches(self.board, board_target)


@dataclasses.dataclass
class Supply:
    name: str
    type: str
    port: str = "auto"


@dataclasses.dataclass
class Dongle:
    """A Bluetooth controller: an nRF52840 dongle running an H4 HCI UART
    firmware, by serial port, or any Bumble transport."""

    name: str
    port: str


@dataclasses.dataclass
class Lab:
    path: str = None
    devices: dict = dataclasses.field(default_factory=dict)
    supplies: dict = dataclasses.field(default_factory=dict)
    dongles: dict = dataclasses.field(default_factory=dict)

    @classmethod
    def load(cls, path):
        import yaml

        try:
            with open(path) as f:
                data = yaml.safe_load(f) or {}
        except OSError as e:
            raise LabError(f"cannot read lab file: {e}") from None
        except yaml.YAMLError as e:
            raise LabError(f"{path}: invalid lab file: {e}") from None
        try:
            return cls.parse(data, path)
        except (AttributeError, KeyError, TypeError, ValueError) as e:
            raise LabError(f"{path}: invalid lab file: {e}") from None

    @classmethod
    def parse(cls, data, path=None):
        if "watches" in data:
            raise ValueError("`watches` is now `devices`")
        unknown = set(data) - {"devices", "supplies", "dongles"}
        if unknown:
            raise ValueError(f"unknown sections {sorted(unknown)}")
        lab = cls(path=path)
        for name, entry in (data.get("supplies") or {}).items():
            lab.supplies[name] = Supply(name=name, **entry)
            if lab.supplies[name].type not in power.TYPES:
                raise ValueError(f"supply {name}: unknown type {entry['type']!r}")
        for name, entry in (data.get("dongles") or {}).items():
            lab.dongles[name] = Dongle(name=name, **entry)
        for name, entry in (data.get("devices") or {}).items():
            lab.devices[name] = Device(name=name, **entry)
        lab._check()
        return lab

    def _check(self):
        powered = {}
        for device in self.devices.values():
            _check_voltage(device)
            if device.supply is None:
                continue
            if device.supply not in self.supplies:
                raise ValueError(f"device {device.name}: no supply {device.supply!r}")
            if device.supply in powered:
                raise ValueError(
                    f"supply {device.supply} powers both {powered[device.supply]} "
                    f"and {device.name}"
                )
            powered[device.supply] = device.name

    def powered_by(self, supply):
        """The device the supply called ``supply`` powers, or None."""
        for device in self.devices.values():
            if device.supply == supply:
                return device
        return None

    def device_for(self, board_target, name=None):
        """The device running ``board_target``: the one called ``name``, or
        the only one that matches. None when no device matches."""
        if name is not None:
            if name not in self.devices:
                raise LabError(f"{self.path}: no device {name!r}")
            device = self.devices[name]
            if not device.matches(board_target):
                raise LabError(
                    f"device {name} is a {device.board}, the build is for {board_target}"
                )
            return device
        matching = [d for d in self.devices.values() if d.matches(board_target)]
        if len(matching) > 1:
            names = ", ".join(w.name for w in matching)
            raise LabError(
                f"several devices run {board_target} ({names}), "
                "pick one with --device"
            )
        return matching[0] if matching else None

    def device_on(self, port):
        """The device whose debug serial port is ``port``, or None."""
        for device in self.devices.values():
            if device.serial and _same_port(device.serial, port):
                return device
        return None

    def dongle_ports(self):
        return [dongle.port for dongle in self.dongles.values()]


def _check_voltage(device):
    voltage = device.voltage
    if voltage is None:
        if device.supply is not None:
            raise ValueError(
                f"device {device.name}: its supply {device.supply} has no "
                "voltage in the lab; add `voltage:` (in mV)"
            )
        return
    if type(voltage) is not int or voltage <= 0:
        raise ValueError(
            f"device {device.name}: voltage {voltage!r} is not a positive "
            "whole number of millivolts"
        )


def _same_port(a, b):
    # macOS has a tty.* and a cu.* node for each port
    def norm(port):
        head, _, tail = port.rpartition("/")
        return head, tail.removeprefix("tty.").removeprefix("cu.")

    return norm(a) == norm(b)


def default_path():
    """The lab file of $PBL_LAB (or $PBL_ITEST_LAB), else the user's, if
    there is one."""
    path = os.environ.get(ENV) or os.environ.get(LEGACY_ENV)
    if path:
        return path
    config = os.environ.get("XDG_CONFIG_HOME") or os.path.expanduser("~/.config")
    path = os.path.join(config, "pbl", "lab.yaml")
    return path if os.path.isfile(path) else None


def port_present(port):
    """Whether a serial port is there: True or False for a device path,
    None when it cannot tell (``auto``, sockets, Bumble transports)."""
    if port and port.startswith("/dev/"):
        return os.path.exists(port)
    return None
