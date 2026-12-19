# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import socket
import struct
import subprocess
import threading
import time
from pathlib import Path

import pysoem
import pytest
import yaml

# The master's end and the device's end of the veth pair
IF_MASTER = "ecat0"
IF_DEVICE = "ecat1"

BASE = Path(__file__).resolve().parents[3]
DRIVE = "samples/subsys/ethercat/drive"


def pytest_addoption(parser):
    parser.addoption(
        "--build-dir",
        default=os.environ.get("ETHERCAT_TEST_BUILD", "/tmp/ethercat-test"),
    )


def _sh(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if check and r.returncode != 0:
        pytest.fail(f"{' '.join(cmd)} failed:\n{r.stdout}{r.stderr}", pytrace=False)
    return r


@pytest.fixture(scope="session")
def link():
    """A veth pair, in the container's network namespace."""
    _sh("ip", "link", "del", IF_MASTER, check=False)
    _sh("ip", "link", "add", IF_MASTER, "type", "veth", "peer", "name", IF_DEVICE)
    for ifname in (IF_MASTER, IF_DEVICE):
        _sh("ip", "link", "set", ifname, "up")
    yield
    _sh("ip", "link", "del", IF_MASTER, check=False)


@pytest.fixture(scope="session")
def build(pytestconfig):
    """Builds a sample for native, once: its executable."""
    root = Path(pytestconfig.getoption("--build-dir"))
    built = {}

    def _build(sample):
        if sample not in built:
            out = root / sample.replace("/", "_")
            _sh(
                "cmake",
                "-G",
                "Ninja",
                "-S",
                str(BASE / sample),
                "-B",
                str(out),
                "-DBOARD=native",
            )
            _sh("ninja", "-C", str(out))
            built[sample] = out / "pebbleos"
        return built[sample]

    return _build


@pytest.fixture(scope="session")
def od():
    """The drive's object dictionary description."""
    with open(BASE / DRIVE / "od.yaml") as f:
        return yaml.safe_load(f)


class Device:
    """A native build on the device's end of the veth pair, its console kept."""

    def __init__(self, exe):
        self._cond = threading.Condition()
        self.log = []
        self.proc = subprocess.Popen(
            [str(exe), "-E", IF_DEVICE],
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            cwd=exe.parent,
        )
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.proc.stdout:
            with self._cond:
                self.log.append(line.rstrip("\n"))
                self._cond.notify_all()

    def wait_for(self, text, timeout=10):
        with self._cond:
            if not self._cond.wait_for(
                lambda: any(text in l for l in self.log), timeout
            ):
                pytest.fail(
                    f"no '{text}' from the device:\n" + "\n".join(self.log),
                    pytrace=False,
                )

    def stop(self):
        self.proc.terminate()
        self.proc.wait(5)


@pytest.fixture
def drive(link, build):
    """The drive sample, started for the test."""
    dev = Device(build(DRIVE))
    dev.wait_for("drive: EtherCAT device started")
    yield dev
    dev.stop()


@pytest.fixture
def master(drive):
    """A master on the drive's segment, in PreOp, the slave found."""
    m = pysoem.Master()
    m.open(IF_MASTER)
    n = m.config_init()
    if n != 1:
        m.close()
        pytest.fail(f"{n} slaves found, expected 1", pytrace=False)
    yield m
    try:
        m.state = pysoem.INIT_STATE
        m.write_state()
    finally:
        m.close()


def wait_state(m, state, timeout=2.0):
    """Waits for the slave to show @p state, returning what it shows last."""
    s = m.slaves[0]
    end = time.monotonic() + timeout
    while True:
        m.read_state()
        if s.state == state or time.monotonic() > end:
            return s.state
        time.sleep(0.01)


def request(m, state):
    """Requests @p state, an AL control value."""
    s = m.slaves[0]
    s.state = state
    s.write_state()


class Raw:
    """Datagrams of the master's own, for what the master library does not expose."""

    ETHERTYPE = 0x88A4
    FPRD = 4
    STATION = 0x1001

    def __init__(self):
        self.s = socket.socket(
            socket.AF_PACKET, socket.SOCK_RAW, socket.htons(self.ETHERTYPE)
        )
        self.s.bind((IF_MASTER, self.ETHERTYPE))
        self.s.settimeout(0.5)
        self.idx = 0

    def read(self, addr, length):
        """Reads @p length bytes at @p addr of the slave, by its configured station address."""
        # Indexes the master library does not use
        self.idx = 0xF0 | ((self.idx + 1) & 0x0F)
        dgram = struct.pack(
            "<BBHHHH", self.FPRD, self.idx, self.STATION, addr, length, 0
        )
        dgram += bytes(length) + b"\0\0"
        # Processed frames come back with the locally administered bit set in their source
        frame = b"\xff" * 6 + bytes([0x00, 0, 0, 0, 0, 0xEC])
        frame += struct.pack(">H", self.ETHERTYPE)
        frame += struct.pack("<H", len(dgram) | 0x1000) + dgram
        # The master's frames pile up in the socket while process data runs: drop them, or the
        # reply may not find room.
        self.s.setblocking(False)
        try:
            while self.s.recv(2048):
                pass
        except BlockingIOError:
            pass
        self.s.settimeout(0.5)
        self.s.send(frame.ljust(60, b"\0"))
        end = time.monotonic() + 1
        while time.monotonic() < end:
            try:
                rx = self.s.recv(2048)
            except TimeoutError:
                break
            if rx[6] & 0x02 and rx[17] == self.idx:
                wkc = struct.unpack_from("<H", rx, 26 + length)[0]
                assert wkc == 1, f"FPRD 0x{addr:04x}: WKC {wkc}"
                return rx[26 : 26 + length]
        pytest.fail(f"FPRD 0x{addr:04x}: no reply", pytrace=False)

    def close(self):
        self.s.close()


@pytest.fixture
def raw(master):
    r = Raw()
    yield r
    r.close()


# Process data of the drive
OUTPUTS = struct.Struct("<Hbii")
INPUTS = struct.Struct("<Hbii")


class ProcessData:
    """The master's process data cycle, on a thread of its own."""

    def __init__(self, m, period=0.002):
        self.m = m
        self.s = m.slaves[0]
        self.period = period
        self.controlword = 0
        self.mode = 0
        self.target_position = 0
        self.target_velocity = 0
        self.cycles = 0
        self.wkc_errors = 0
        self.inputs = None
        self._lock = threading.Lock()
        self._stop = threading.Event()
        self._thread = threading.Thread(target=self._run, daemon=True)

    def _run(self):
        expected = self.m.expected_wkc
        while not self._stop.is_set():
            with self._lock:
                self.s.output = OUTPUTS.pack(
                    self.controlword,
                    self.mode,
                    self.target_position,
                    self.target_velocity,
                )
            self.m.send_processdata()
            wkc = self.m.receive_processdata(2000)
            with self._lock:
                self.cycles += 1
                if wkc != expected:
                    self.wkc_errors += 1
                else:
                    self.inputs = self._unpack(bytes(self.s.input))
            time.sleep(self.period)

    @staticmethod
    def _unpack(data):
        if len(data) == INPUTS.size:
            return INPUTS.unpack(data)
        # The statusword and the mode only, after a remap
        return struct.unpack("<Hb", data[:3])

    def __enter__(self):
        self._thread.start()
        return self

    def __exit__(self, *exc):
        self._stop.set()
        self._thread.join()

    def set(self, **kw):
        with self._lock:
            for key, value in kw.items():
                setattr(self, key, value)

    def get(self):
        with self._lock:
            return self.inputs

    def wait(self, check, timeout=3.0):
        """Waits for @p check to hold on the inputs, returning the last ones."""
        end = time.monotonic() + timeout
        while True:
            inputs = self.get()
            if inputs is not None and check(*inputs):
                return inputs
            if time.monotonic() > end:
                return inputs
            time.sleep(0.01)
