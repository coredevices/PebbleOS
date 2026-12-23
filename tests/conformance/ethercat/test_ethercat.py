# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import struct
import subprocess
import sys
import time

import pysoem
import pytest
from conftest import BASE, DRIVE, IF_MASTER, ProcessData, request, wait_state

INIT = pysoem.INIT_STATE
PREOP = pysoem.PREOP_STATE
BOOT = pysoem.BOOT_STATE
SAFEOP = pysoem.SAFEOP_STATE
OP = pysoem.OP_STATE
ERROR = 0x10
ACK = 0x10

AL_INVALID_STATE_CHANGE = 0x0011
AL_UNKNOWN_STATE = 0x0012
AL_BOOT_NOT_SUPPORTED = 0x0013
AL_INVALID_OUTPUT_CONFIG = 0x001D
AL_DC_SYNC0_CYCLE = 0x0036

ABORT_UNSUPPORTED = 0x06010000
ABORT_READ_ONLY = 0x06010002
ABORT_NO_OBJECT = 0x06020000
ABORT_DATA_STATE = 0x08000022

SW_STATE = 0x6F
SW_SWITCH_ON_DISABLED = 0x40
SW_READY_TO_SWITCH_ON = 0x21
SW_SWITCHED_ON = 0x23
SW_OPERATION_ENABLED = 0x27
SW_FAULT_MASK = 0x4F
SW_FAULT = 0x08

CW_SHUTDOWN = 0x06
CW_SWITCH_ON = 0x07
CW_ENABLE = 0x0F
CW_FAULT_RESET = 0x80

MODE_PV = 3
MODE_CSP = 8
MODE_CSV = 9

# Outputs: controlword, modes_of_operation, target_position, target_velocity; inputs: statusword,
# modes_of_operation_display, then position_actual_value, velocity_actual_value
OUT_LEN = 11
IN_LEN = 11


def u32(data):
    return struct.unpack("<I", data[:4])[0]


def u16(data):
    return struct.unpack("<H", data[:2])[0]


def abort_code(excinfo):
    return excinfo.value.abort_code


def to_safeop(m, size=OUT_LEN + IN_LEN):
    """Maps the process data, which takes the slave to SafeOp."""
    assert m.config_map() == size
    assert wait_state(m, SAFEOP) == SAFEOP


def to_op(m):
    request(m, OP)
    assert wait_state(m, OP) == OP


def test_scan(master, od):
    s = master.slaves[0]
    dev = od["device"]
    assert s.man == dev.get("vendor_id", 0)
    assert s.id == dev["product_code"]
    assert s.rev == dev["revision"]
    assert s.name == dev["name"]
    assert u32(s.sdo_read(0x1000, 0)) == dev["type"]


# State machine


def test_esm_up_and_down(master):
    m = master
    assert wait_state(m, PREOP) == PREOP
    to_safeop(m)
    to_op(m)
    for state in (SAFEOP, PREOP, INIT):
        request(m, state)
        assert wait_state(m, state) == state
        assert m.slaves[0].al_status == 0


def test_esm_down_from_op_to_init(master):
    m = master
    to_safeop(m)
    to_op(m)
    request(m, INIT)
    assert wait_state(m, INIT) == INIT


@pytest.mark.parametrize(
    "start, req, code",
    [
        (INIT, SAFEOP, AL_INVALID_STATE_CHANGE),
        (INIT, OP, AL_INVALID_STATE_CHANGE),
        (PREOP, OP, AL_INVALID_STATE_CHANGE),
        (INIT, BOOT, AL_BOOT_NOT_SUPPORTED),
        (PREOP, BOOT, AL_INVALID_STATE_CHANGE),
        (PREOP, 0x05, AL_UNKNOWN_STATE),
    ],
)
def test_esm_refused(master, start, req, code):
    m = master
    s = m.slaves[0]
    request(m, start)
    assert wait_state(m, start) == start

    request(m, req)
    assert wait_state(m, start | ERROR) == start | ERROR
    assert s.al_status == code

    # Ignored until acknowledged
    request(m, PREOP if start == INIT else SAFEOP)
    time.sleep(0.1)
    assert wait_state(m, start | ERROR, 0.2) == start | ERROR

    request(m, start | ACK)
    assert wait_state(m, start) == start
    assert s.al_status == 0


def test_esm_safeop_without_process_data_sms(master):
    """The SyncManagers of the process data are left disabled."""
    m = master
    request(m, SAFEOP)
    assert wait_state(m, PREOP | ERROR) == PREOP | ERROR
    assert m.slaves[0].al_status == AL_INVALID_OUTPUT_CONFIG


def test_esm_sync0_cycle_too_short(master):
    m = master
    to_safeop(m)
    request(m, PREOP)
    assert wait_state(m, PREOP) == PREOP
    assert m.config_dc()
    m.slaves[0].dc_sync(True, 100000)
    request(m, SAFEOP)
    assert wait_state(m, PREOP | ERROR) == PREOP | ERROR
    assert m.slaves[0].al_status == AL_DC_SYNC0_CYCLE


# SDO


def test_sdo_expedited(master, od):
    s = master.slaves[0]
    assert u32(s.sdo_read(0x1018, 2)) == od["device"]["product_code"]
    s.sdo_write(0x2000, 0, struct.pack("<H", 0))
    assert u16(s.sdo_read(0x2000, 0)) == 0


def test_sdo_normal(master, od):
    s = master.slaves[0]
    assert s.sdo_read(0x1008, 0).decode() == od["device"]["name"]


def test_sdo_normal_download(master):
    s = master.slaves[0]
    s.sdo_write(0x2001, 0, b"in one message")
    assert s.sdo_read(0x2001, 0) == b"in one message"


def test_sdo_segmented(master, od):
    s = master.slaves[0]
    label = next(o for o in od["objects"] if o["name"] == "label")
    assert s.sdo_read(0x2001, 0).decode() == label["default"]

    text = ("segmented download of a label longer than one mailbox " * 3)[:180]
    s.sdo_write(0x2001, 0, text.encode())
    assert s.sdo_read(0x2001, 0).decode() == text


def test_sdo_no_object(master):
    s = master.slaves[0]
    with pytest.raises(pysoem.SdoError) as e:
        s.sdo_read(0x2100, 0)
    assert abort_code(e) == ABORT_NO_OBJECT


def test_sdo_read_only(master):
    s = master.slaves[0]
    with pytest.raises(pysoem.SdoError) as e:
        s.sdo_write(0x1018, 1, struct.pack("<I", 1))
    assert abort_code(e) == ABORT_READ_ONLY


def test_sdo_complete_access_refused(master):
    s = master.slaves[0]
    with pytest.raises(pysoem.SdoError) as e:
        s.sdo_read(0x1018, 1, ca=True)
    assert abort_code(e) == ABORT_UNSUPPORTED


# PDO


def test_pdo_config_map(master):
    m = master
    to_safeop(m)
    s = m.slaves[0]
    assert len(s.output) == OUT_LEN
    assert len(s.input) == IN_LEN
    assert m.expected_wkc == 3


def test_pdo_remap_in_preop(master):
    m = master
    s = m.slaves[0]
    s.sdo_write(0x1C13, 0, bytes([0]))
    s.sdo_write(0x1C13, 1, struct.pack("<H", 0x1A00))
    s.sdo_write(0x1C13, 0, bytes([1]))

    to_safeop(m, OUT_LEN + 3)
    assert len(s.input) == 3

    with ProcessData(m) as pd:
        sw, display = pd.wait(lambda *i: True)
        assert pd.wkc_errors == 0
    assert sw & SW_STATE == SW_SWITCH_ON_DISABLED, f"0x{sw:04x}"
    assert display == 0


def test_pdo_remap_in_safeop_refused(master):
    m = master
    to_safeop(m)
    with pytest.raises(pysoem.SdoError) as e:
        m.slaves[0].sdo_write(0x1C13, 0, bytes([0]))
    assert abort_code(e) == ABORT_DATA_STATE


# CiA 402 over the process data


def enable(pd, mode):
    pd.set(mode=mode, controlword=CW_SHUTDOWN)
    sw, *_ = pd.wait(lambda sw, *_: sw & SW_STATE == SW_READY_TO_SWITCH_ON)
    assert sw & SW_STATE == SW_READY_TO_SWITCH_ON, f"0x{sw:04x}"
    pd.set(controlword=CW_SWITCH_ON)
    sw, *_ = pd.wait(lambda sw, *_: sw & SW_STATE == SW_SWITCHED_ON)
    assert sw & SW_STATE == SW_SWITCHED_ON, f"0x{sw:04x}"
    pd.set(controlword=CW_ENABLE)
    sw, display, *_ = pd.wait(lambda sw, *_: sw & SW_STATE == SW_OPERATION_ENABLED)
    assert sw & SW_STATE == SW_OPERATION_ENABLED, f"0x{sw:04x}"
    assert display == mode


@pytest.fixture
def operational(master):
    to_safeop(master)
    to_op(master)
    with ProcessData(master) as pd:
        sw, *_ = pd.wait(lambda sw, *_: sw & SW_STATE == SW_SWITCH_ON_DISABLED)
        assert sw & SW_STATE == SW_SWITCH_ON_DISABLED, f"0x{sw:04x}"
        yield pd
        assert pd.wkc_errors == 0


def test_cia402_csv(operational):
    pd = operational
    enable(pd, MODE_CSV)
    for target in (1000, -500):
        pd.set(target_velocity=target)
        _, _, _, velocity = pd.wait(lambda *i, t=target: abs(i[3] - t) <= 10, 3.0)
        assert abs(velocity - target) <= 10, velocity


def test_cia402_csp(operational):
    pd = operational
    enable(pd, MODE_CSP)
    _, _, start, _ = pd.get()
    for target in (start + 20000, start - 5000):
        pd.set(target_position=target)
        _, _, position, _ = pd.wait(lambda *i, t=target: abs(i[2] - t) <= 10, 3.0)
        assert abs(position - target) <= 10, position


def test_cia402_pv(operational):
    pd = operational
    pd.set(target_velocity=2000)
    enable(pd, MODE_PV)
    sw, _, _, velocity = pd.wait(lambda sw, *_: sw & (1 << 10), 3.0)
    assert sw & (1 << 10), f"0x{sw:04x}"
    assert abs(velocity - 2000) <= 10


def test_cia402_leaving_op_aborts_connection(master):
    m = master
    s = m.slaves[0]
    emergencies = []
    s.add_emergency_callback(emergencies.append)
    to_safeop(m)
    to_op(m)
    with ProcessData(m) as pd:
        pd.wait(lambda sw, *_: sw & SW_STATE == SW_SWITCH_ON_DISABLED)
        enable(pd, MODE_CSV)
        request(m, SAFEOP)
        assert wait_state(m, SAFEOP) == SAFEOP
        # The inputs keep coming in SafeOp
        sw, *_ = pd.wait(lambda sw, *_: sw & SW_FAULT_MASK == SW_FAULT)
        assert sw & SW_FAULT_MASK == SW_FAULT, f"0x{sw:04x}"
    # Communication error, as the abort connection option code (0x6007) 1 says
    assert u16(s.sdo_read(0x603F, 0)) == 0x8100
    assert [e.error_code for e in emergencies] == [0x8100]


@pytest.mark.skip(reason="the POSIX controller's watchdogs never expire")
def test_outputs_watchdog():
    pass


# Distributed clocks


@pytest.mark.parametrize("cycle_ns", [1000000])
def test_dc_sync0(master, raw, cycle_ns):
    m = master
    to_safeop(m)
    # SYNC0 runs the cycles if active when entering SafeOp
    request(m, PREOP)
    assert wait_state(m, PREOP) == PREOP
    assert m.config_dc()
    m.slaves[0].dc_sync(True, cycle_ns)
    request(m, SAFEOP)
    assert wait_state(m, SAFEOP) == SAFEOP
    assert raw.read(0x0204, 4)[0] & 0x0F04 == 0x0004, "cycles not on SYNC0"
    to_op(m)
    with ProcessData(m, period=cycle_ns / 1e9) as pd:
        pd.wait(lambda sw, *_: sw & SW_STATE == SW_SWITCH_ON_DISABLED)
        enable(pd, MODE_CSV)
        pd.set(target_velocity=3000)
        time.sleep(5)
        _, _, _, velocity = pd.get()
        assert pd.wkc_errors == 0
        assert pd.cycles > 5 / (cycle_ns / 1e9) / 4
    assert abs(velocity - 3000) <= 10

    # Without frames from the master, SYNC0 still brings new inputs
    pd_in = struct.unpack("<H", raw.read(0x0818, 2))[0]
    first = raw.read(pd_in, IN_LEN)
    time.sleep(0.2)
    assert raw.read(pd_in, IN_LEN)[3:7] != first[3:7]


# Emergency


def test_emergency(master):
    m = master
    s = m.slaves[0]
    received = []
    s.add_emergency_callback(received.append)

    s.sdo_write(0x2000, 0, struct.pack("<H", 0x2310))
    assert u16(s.sdo_read(0x603F, 0)) == 0x2310
    assert s.sdo_read(0x1001, 0)[0] != 0
    end = time.monotonic() + 2
    while not received and time.monotonic() < end:
        s.sdo_read(0x1001, 0)
    assert received, "no emergency"
    assert received[0].error_code == 0x2310


# The sample's own master


@pytest.mark.parametrize("dc", [True, False])
def test_sample_master(drive, dc):
    cmd = [sys.executable, str(BASE / DRIVE / "master.py"), "--interface", IF_MASTER]
    r = subprocess.run(
        cmd + ([] if dc else ["--no-dc"]),
        capture_output=True,
        text=True,
        timeout=60,
        check=False,
    )
    print(r.stdout)
    assert r.returncode == 0, f"{r.stdout}{r.stderr}\ndevice:\n" + "\n".join(drive.log)
    assert "done" in r.stdout
