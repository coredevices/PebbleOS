# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import json
import os

from pbl import power
from pbl.command import PblCommand
from pbl.power import daemon

ACTIONS = ("on", "off", "cycle", "status", "measure", "start", "stop")
DEFAULT_MEASURE_S = 10.0


def start_voltage(voltage, supply, device):
    """The voltage to start the supply called ``supply`` at: ``voltage``,
    else the voltage of the ``device`` it powers in the lab."""
    if voltage is None and device is not None:
        voltage = device.voltage
    if voltage is None:
        raise power.PowerError(
            f"supply {supply} powers no device with a voltage in the lab: "
            "pass --voltage"
        )
    return voltage


class Power(PblCommand):
    group = "device"

    def __init__(self):
        super().__init__(
            "power",
            "Power the device from the lab's supply",
            "Power the device on, off or through a cycle, or measure the "
            "current it draws, with the supply the lab wires to its battery "
            "terminals. A background process holds the supply from 'on' to "
            "'off', so other commands run while the device stays powered.",
        )

    def do_add_parser(self, parser_adder):
        parser = self.add_subparser(parser_adder)
        parser.add_argument(
            "action",
            choices=ACTIONS,
            help="on, off, cycle; status; measure for --seconds, or start "
            "and stop a measurement around other work",
        )
        parser.add_argument(
            "--supply",
            metavar="NAME",
            help="The lab's supply to use (default: the device's)",
        )
        parser.add_argument(
            "--voltage",
            type=int,
            metavar="MV",
            help="Voltage to supply, in millivolts (default: the device's from "
            "the lab when on or cycle starts the supply, else leave it as is)",
        )
        parser.add_argument(
            "--off-time",
            type=float,
            default=power.DEFAULT_OFF_S,
            metavar="S",
            help="How long cycle leaves the device off (default: %(default)s s)",
        )
        parser.add_argument(
            "--seconds",
            type=float,
            default=DEFAULT_MEASURE_S,
            metavar="S",
            help="How long measure measures (default: %(default)s s)",
        )
        parser.add_argument(
            "--name",
            default="measurement",
            help="Name of the measurement, and of its saved files",
        )
        parser.add_argument(
            "--save",
            metavar="DIR",
            help="Save the measurement in DIR: a JSON summary and a CSV of 1 ms means",
        )
        parser.add_argument("--json", action="store_true", help="Print JSON")
        return parser

    def _lab_supply(self, args):
        lab = self.lab()
        if lab is None:
            self.die(
                "no lab file: pass --lab, set $PBL_LAB or write ~/.config/pbl/lab.yaml"
            )
        if args.supply:
            if args.supply not in lab.supplies:
                self.die(f"{lab.path}: no supply {args.supply!r}")
            return lab.supplies[args.supply], lab.powered_by(args.supply)

        name = getattr(args, "device", None)
        if name is not None:
            device = lab.devices.get(name)
            if device is None:
                self.die(f"{lab.path}: no device {name!r}")
        else:
            build = self.build_dir(configured=False)
            if not build.configured:
                self.die("no build to find the device from: pass --device or --supply")
            device = self.lab_device(build)
            if device is None:
                self.die(f"no device in the lab runs {build.board}")
        if device.supply is None:
            self.die(f"device {device.name} has no supply in the lab")
        return lab.supplies[device.supply], device

    def do_run(self, args, unknown):
        entry, device = self._lab_supply(args)
        if not args.json:
            what = f"supply {entry.name} ({entry.type}, {entry.port})"
            if device is not None:
                what += f", powering device {device.name}"
                if device.voltage is not None:
                    what += f" at {device.voltage} mV"
            self.inf(f"lab: {what}")
        if self.dry_run:
            return 0

        self.wait_for_supply(entry)
        key = power.lock_key(entry.type, entry.port)
        try:
            if args.action in ("on", "cycle") and not daemon.running(key):
                daemon.start(
                    key,
                    entry.type,
                    entry.port,
                    entry.name,
                    start_voltage(args.voltage, entry.name, device),
                )
            elif not daemon.running(key):
                if args.action == "status":
                    return self._print({"supply": entry.name, "running": False}, args)
                if args.action == "off":
                    # Nothing holds the supply: switch it off directly.
                    with (
                        self.holding([(key, f"supply {entry.name}")]),
                        power.open_supply(entry.type, entry.port) as supply,
                    ):
                        supply.off()
                    return 0
                self.die(f"supply {entry.name} is not on: run 'pbl power on' first")
            return self._act(key, args)
        except (daemon.DaemonError, power.PowerError) as e:
            self.die(str(e))

    def _act(self, key, args):
        if args.voltage is not None and args.action != "off":
            daemon.request(key, "voltage", voltage_mv=args.voltage)
        if args.action == "cycle":
            reply = daemon.request(key, "cycle", off_s=args.off_time)
        elif args.action == "measure":
            reply = daemon.request(
                key,
                "measure",
                timeout=args.seconds + 30,
                seconds=args.seconds,
                name=args.name,
                save=self._save_dir(args),
            )
        elif args.action == "start":
            reply = daemon.request(key, "start", name=args.name)
        elif args.action == "stop":
            reply = daemon.request(key, "stop", save=self._save_dir(args))
        elif args.action == "off":
            reply = daemon.stop(key)
        else:
            reply = daemon.request(key, args.action)
        return self._print(reply, args)

    @staticmethod
    def _save_dir(args):
        return os.path.abspath(args.save) if args.save else None

    def _print(self, reply, args):
        if args.json:
            print(json.dumps(reply.get("measurement", reply), indent=2))
        elif "text" in reply:
            print(reply["text"])
        elif reply.get("running") is False:
            print(f"{reply['supply']}: no daemon holds it")
        else:
            state = {True: "on", False: "off", None: "unknown"}[reply["powered"]]
            line = f"{reply['supply']}: {state} at {reply['voltage_mv']} mV"
            if reply["recording"]:
                line += f", recording {reply['recording']}"
            print(line + f" (daemon pid {reply['pid']})")
        return 0
