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
import sys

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
    #: The USB selector each resolved port was given as, by port.
    selectors: dict = dataclasses.field(default_factory=dict)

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
    def parse(cls, data, path=None, ports=None):
        """``ports``: the host's USB serial ports (:func:`usb_ports`), listed
        when a selector needs them and none are given."""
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
        lab._resolve_usb(ports)
        return lab

    def _resolve_usb(self, ports):
        entries = [(device, "serial") for device in self.devices.values()]
        entries += [(supply, "port") for supply in self.supplies.values()]
        entries += [(dongle, "port") for dongle in self.dongles.values()]
        for device, field in entries:
            selector = getattr(device, field)
            if not is_usb_selector(selector):
                continue
            if ports is None:
                ports = usb_ports()
            try:
                port = resolve_usb(selector, ports)
            except ValueError as e:
                raise ValueError(f"{device.name}: {e}") from None
            if port is not None:
                setattr(device, field, port)
                self.selectors[port] = selector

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
    if is_usb_selector(port):
        return False
    return None


USB_PREFIX = "usb:"


@dataclasses.dataclass(frozen=True)
class UsbPort:
    device: str
    vid: int
    pid: int
    serial_number: str = None
    #: The USB interface the port belongs to, None when unknown.
    interface: int = None


def is_usb_selector(port):
    return isinstance(port, str) and port.startswith(USB_PREFIX)


def parse_usb_selector(selector):
    """``usb:VID:PID[:SERIAL][#N]`` as (vid, pid, serial, index)."""
    spec, _, index = selector.removeprefix(USB_PREFIX).partition("#")
    parts = spec.split(":", 2)
    try:
        if len(parts) < 2:
            raise ValueError
        vid, pid = int(parts[0], 16), int(parts[1], 16)
        index = int(index) if index else None
    except ValueError:
        raise ValueError(
            f"invalid USB port {selector!r}, expected usb:VID:PID[:SERIAL][#N]"
        ) from None
    if index is not None and index < 0:
        raise ValueError(f"invalid USB port {selector!r}: negative port number")
    serial = parts[2] if len(parts) > 2 and parts[2] else None
    return vid, pid, serial, index


def resolve_usb(selector, ports):
    """The port of ``ports`` that ``selector`` names, or None when no device
    matches. A device's ports are numbered from 0 in interface order; nodes
    on the same interface are one port."""
    vid, pid, serial, index = parse_usb_selector(selector)
    matching = [
        p
        for p in ports
        if p.vid == vid
        and p.pid == pid
        and (serial is None or p.serial_number == serial)
    ]
    if not matching:
        return None
    serials = sorted({p.serial_number or "" for p in matching})
    if len(serials) > 1:
        raise ValueError(
            f"{selector} matches several devices ({', '.join(serials)}), "
            "add the serial number"
        )
    interfaces = {}
    for p in matching:
        key = p.interface if p.interface is not None else p.device
        interfaces.setdefault(key, []).append(p)
    keys = sorted(interfaces, key=lambda k: (isinstance(k, str), k))
    if index is None:
        if len(keys) > 1:
            choices = ", ".join(
                f"#{i} {_preferred(interfaces[k]).device}" for i, k in enumerate(keys)
            )
            raise ValueError(
                f"{selector} has {len(keys)} serial ports ({choices}), pick one"
            )
        index = 0
    if index >= len(keys):
        raise ValueError(f"{selector}: the device has {len(keys)} serial ports")
    return _preferred(interfaces[keys[index]]).device


def _preferred(nodes):
    # macOS: a vendor driver's node beside the generic CDC one
    return min(nodes, key=lambda p: ("usbmodem" in p.device, p.device))


def usb_ports():
    """The host's USB serial ports."""
    try:
        from serial.tools import list_ports
    except ImportError:
        raise ValueError("USB ports need pyserial") from None

    interfaces = _macos_interfaces() if sys.platform == "darwin" else {}
    ports = []
    for p in list_ports.comports():
        if p.vid is None:
            continue
        if sys.platform == "darwin":
            interface = interfaces.get(p.device)
        else:
            interface = _location_interface(p.location)
        ports.append(UsbPort(p.device, p.vid, p.pid, p.serial_number, interface))
    return ports


def _location_interface(location):
    # Linux: <bus>-<ports>:<config>.<interface>
    _, sep, tail = (location or "").rpartition(":")
    if not sep:
        return None
    try:
        return int(tail.partition(".")[2])
    except ValueError:
        return None


def _macos_interfaces():
    try:
        from serial.tools import list_ports_osx as osx

        interfaces = {}
        for service in osx.GetIOServicesByType("IOSerialBSDClient"):
            interface = osx.GetParentDeviceByType(service, "IOUSBHostInterface")
            if interface is None:
                continue
            device = osx.get_string_property(service, "IOCalloutDevice")
            interfaces[device] = osx.get_int_property(
                interface, "bInterfaceNumber", osx.kCFNumberSInt32Type
            )
        return interfaces
    except (ImportError, OSError, AttributeError, ValueError):
        return {}
