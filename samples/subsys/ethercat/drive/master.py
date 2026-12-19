#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""EtherCAT master for the drive sample.

Finds the drive, maps its process data and takes it to Op, with distributed
clocks unless told not to, then enables it in cyclic synchronous velocity,
cyclic synchronous position and profile velocity, checking that it follows
its targets, quick stops it and takes it back to Init.
"""

import argparse
import struct
import sys
import threading
import time

import pysoem

OUTPUTS = struct.Struct("<Hbii")
INPUTS = struct.Struct("<Hbii")

SW_STATE = 0x6F
SW_SWITCH_ON_DISABLED = 0x40
SW_READY_TO_SWITCH_ON = 0x21
SW_SWITCHED_ON = 0x23
SW_OPERATION_ENABLED = 0x27
SW_TARGET_REACHED = 1 << 10

CW_SHUTDOWN = 0x06
CW_SWITCH_ON = 0x07
CW_ENABLE = 0x0F
CW_QUICK_STOP = 0x0B

MODE_PV = 3
MODE_CSP = 8
MODE_CSV = 9


class Cycle:
    """The process data exchange, every period, on a thread of its own."""

    def __init__(self, master, period):
        self.master = master
        self.slave = master.slaves[0]
        self.period = period
        self.outputs = [0, 0, 0, 0]
        self.inputs = (0, 0, 0, 0)
        self.lock = threading.Lock()
        self.stop = threading.Event()
        self.thread = threading.Thread(target=self.run, daemon=True)

    def run(self):
        while not self.stop.is_set():
            with self.lock:
                self.slave.output = OUTPUTS.pack(*self.outputs)
            self.master.send_processdata()
            if self.master.receive_processdata(2000) == self.master.expected_wkc:
                with self.lock:
                    self.inputs = INPUTS.unpack(bytes(self.slave.input))
            time.sleep(self.period)

    def set(self, controlword=None, mode=None, position=None, velocity=None):
        with self.lock:
            for i, value in enumerate((controlword, mode, position, velocity)):
                if value is not None:
                    self.outputs[i] = value

    def wait(self, check, what, timeout=3):
        end = time.monotonic() + timeout
        while time.monotonic() < end:
            with self.lock:
                inputs = self.inputs
            if check(*inputs):
                return inputs
            time.sleep(0.01)
        sys.exit(f"{what}: statusword 0x{inputs[0]:04x}, inputs {inputs}")


def enable(cycle, mode):
    cycle.set(mode=mode, controlword=CW_SHUTDOWN)
    cycle.wait(lambda sw, *_: sw & SW_STATE == SW_READY_TO_SWITCH_ON, "ready")
    cycle.set(controlword=CW_SWITCH_ON)
    cycle.wait(lambda sw, *_: sw & SW_STATE == SW_SWITCHED_ON, "switched on")
    cycle.set(controlword=CW_ENABLE)
    cycle.wait(
        lambda sw, d, *_: sw & SW_STATE == SW_OPERATION_ENABLED and d == mode, "enabled"
    )
    print(f"mode {mode}: operation enabled")


def set_state(master, state):
    slave = master.slaves[0]
    slave.state = state
    slave.write_state()
    if master.state_check(state, 2000000) != state:
        sys.exit(f"state 0x{state:02x} refused: AL status code 0x{slave.al_status:04x}")


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument(
        "--interface", required=True, help="network interface of the segment"
    )
    parser.add_argument("--cycle", type=float, default=2, help="cycle time in ms")
    parser.add_argument("--no-dc", action="store_true", help="no distributed clocks")
    args = parser.parse_args()

    master = pysoem.Master()
    master.open(args.interface)
    try:
        if master.config_init() != 1:
            sys.exit("expected one slave")
        slave = master.slaves[0]
        print(f"found {slave.name}")

        if not args.no_dc:
            if not master.config_dc():
                sys.exit("no distributed clocks")
            slave.dc_sync(True, int(args.cycle * 1000000))
        print(f"process data: {master.config_map()} bytes")
        if master.state_check(pysoem.SAFEOP_STATE, 2000000) != pysoem.SAFEOP_STATE:
            set_state(master, pysoem.SAFEOP_STATE)

        cycle = Cycle(master, args.cycle / 1000)
        cycle.thread.start()
        try:
            set_state(master, pysoem.OP_STATE)
            cycle.wait(
                lambda sw, *_: sw & SW_STATE == SW_SWITCH_ON_DISABLED, "disabled"
            )

            enable(cycle, MODE_CSV)
            for target in (1000, -500):
                cycle.set(velocity=target)
                _, _, _, actual = cycle.wait(
                    lambda *i, t=target: abs(i[3] - t) <= 10, "velocity"
                )
                print(f"target velocity {target}: actual {actual}")

            cycle.set(controlword=CW_QUICK_STOP)
            _, _, _, actual = cycle.wait(
                lambda sw, *_: sw & SW_STATE == SW_SWITCH_ON_DISABLED, "quick stop"
            )
            print(f"quick stop: actual {actual}")

            position = cycle.inputs[2]
            cycle.set(position=position)
            enable(cycle, MODE_CSP)
            target = position + 10000
            cycle.set(position=target)
            _, _, actual, _ = cycle.wait(
                lambda *i, t=target: abs(i[2] - t) <= 10, "position"
            )
            print(f"target position {target}: actual {actual}")

            cycle.set(controlword=CW_SHUTDOWN, velocity=2000)
            cycle.wait(
                lambda sw, *_: sw & SW_STATE == SW_READY_TO_SWITCH_ON, "shut down"
            )
            enable(cycle, MODE_PV)
            _, _, _, actual = cycle.wait(
                lambda sw, *_: sw & SW_TARGET_REACHED, "target reached"
            )
            print(f"target reached: actual {actual}")

            cycle.set(controlword=CW_SHUTDOWN)
            cycle.wait(
                lambda sw, *_: sw & SW_STATE == SW_READY_TO_SWITCH_ON, "shut down"
            )
            set_state(master, pysoem.SAFEOP_STATE)
        finally:
            cycle.stop.set()
            cycle.thread.join()
        set_state(master, pysoem.INIT_STATE)
        print("done")
    finally:
        master.close()


if __name__ == "__main__":
    main()
