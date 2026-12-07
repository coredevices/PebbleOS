# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import json

from pbl import lab as labs
from pbl import lock
from pbl.command import PblCommand


def _port(lab, port):
    present = labs.port_present(port)
    key = lock.serial_key(port)
    return {
        "port": port,
        "usb": lab.selectors.get(port),
        "present": present,
        "locked_by": lock.holder(key) if key else None,
    }


class Lab(PblCommand):
    group = "device"

    def __init__(self):
        super().__init__(
            "lab",
            "Show the hardware wired to this host",
            "Show the lab: the devices, power supplies and Bluetooth dongles "
            "wired to this host, whether their ports are there, which session "
            "holds them, and the device the build runs on.",
        )

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        parser.add_argument("--json", action="store_true", help="Print it as JSON")
        return parser

    def _status(self, args):
        lab = self.lab()
        build = self.build_dir(configured=False)
        board = build.board if build.configured else None
        status = {
            "path": lab.path if lab else None,
            "build": {"dir": str(build), "board": board} if board else None,
            "device": None,
            "device_error": None,
            "devices": [],
            "supplies": [],
            "dongles": [],
        }
        if lab is None:
            return status
        if board:
            try:
                device = lab.device_for(board, getattr(args, "device", None))
                status["device"] = device.name if device else None
            except labs.LabError as e:
                status["device_error"] = str(e)
        for device in lab.devices.values():
            status["devices"].append(
                {
                    "name": device.name,
                    "board": device.board,
                    "runs_build": bool(board) and device.matches(board),
                    "serial": _port(lab, device.serial) if device.serial else None,
                    "probe": device.probe,
                    "probe_locked_by": lock.holder(lock.probe_key(device.name)),
                    "supply": device.supply,
                    "voltage_mv": device.voltage,
                    "usb": device.usb,
                }
            )
        for supply in lab.supplies.values():
            status["supplies"].append(
                {"name": supply.name, "type": supply.type, **_port(lab, supply.port)}
            )
        for dongle in lab.dongles.values():
            status["dongles"].append({"name": dongle.name, **_port(lab, dongle.port)})
        return status

    @staticmethod
    def _port_text(entry):
        text = entry["port"]
        if entry["usb"]:
            text += f" ({entry['usb']})"
        if entry["present"] is False:
            text += " (missing)"
        if entry["locked_by"] is not None:
            text += f", in use by {lock.describe(entry['locked_by'])}"
        return text

    def do_run(self, args, unknown):
        status = self._status(args)
        if args.json:
            print(json.dumps(status, indent=2))
            return 0
        if status["path"] is None:
            print(
                "No lab file: pass --lab, set $PBL_LAB or write ~/.config/pbl/lab.yaml"
            )
            return 0

        print(f"lab: {status['path']}")
        if status["build"]:
            build = status["build"]
            on = status["device_error"] or (
                f"on device {status['device']}"
                if status["device"]
                else "on no device in the lab"
            )
            print(f"build: {build['dir']} ({build['board']}), {on}")
        if status["devices"]:
            print("devices:")
        for device in status["devices"]:
            mark = "*" if device["name"] == status["device"] else " "
            print(f" {mark} {device['name']}: {device['board']}")
            if device["serial"]:
                print(f"      serial: {self._port_text(device['serial'])}")
            if device["probe"] or device["probe_locked_by"]:
                probe = device["probe"] or "the board's default"
                if device["probe_locked_by"]:
                    probe += f", in use by {lock.describe(device['probe_locked_by'])}"
                print(f"      probe: {probe}")
            voltage = f"{device['voltage_mv']} mV" if device["voltage_mv"] else None
            if device["supply"]:
                at = f" at {voltage}" if voltage else ""
                print(f"      supply: {device['supply']}{at}")
            elif voltage:
                print(f"      voltage: {voltage}")
            if device["usb"]:
                print(f"      usb: {device['usb']}")
        if status["supplies"]:
            print("supplies:")
        for supply in status["supplies"]:
            print(f"   {supply['name']}: {supply['type']}, {self._port_text(supply)}")
        if status["dongles"]:
            print("dongles:")
        for dongle in status["dongles"]:
            print(f"   {dongle['name']}: {self._port_text(dongle)}")
        return 0
