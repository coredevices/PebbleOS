# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import ipaddress
import os
import re
import socket
import subprocess
import threading
import time
from pathlib import Path

import pytest
from pki import Pki, pem
from scapy.all import AsyncSniffer, conf, get_if_hwaddr

IFNAME = "tap0"
HOST_IPV4 = "192.0.2.1"
DUT_IPV4 = "192.0.2.2"
# The second link, which the stack is not configured on until a test does
IFNAME2 = "tap1"
HOST2_IPV4 = "198.51.100.1"
DUT2_IPV4 = "198.51.100.2"
PREFIX = "2001:db8:1::"
ECHO = 7
# A name the names fixture resolves to the host
SERVER = "server.test"
# A name with an IPv4 and an IPv6 address
DUAL = "dual.test"

conf.verb = 0

BASE = Path(__file__).resolve().parents[3]


def pytest_addoption(parser):
    parser.addoption(
        "--build-dir", default=os.environ.get("NET_TEST_BUILD", "/tmp/net-test")
    )
    parser.addoption("--board", default="native")


def _sh(*cmd, check=True):
    r = subprocess.run(cmd, capture_output=True, text=True, check=False)
    if check and r.returncode != 0:
        pytest.fail(f"{' '.join(cmd)} failed:\n{r.stdout}{r.stderr}", pytrace=False)
    return r


@pytest.fixture(scope="session")
def firmware(pytestconfig):
    build = Path(pytestconfig.getoption("--build-dir"))
    _sh(
        "cmake",
        "-G",
        "Ninja",
        "-S",
        str(BASE / "tests/conformance/net/app"),
        "-B",
        str(build),
        f"-DBOARD={pytestconfig.getoption('--board')}",
        "-DCONFIG_ASAN=y",
        "-DCONFIG_UBSAN=y",
    )
    _sh("ninja", "-C", str(build))
    return build / "pebbleos"


@pytest.fixture
def link():
    """The host end: a TAP interface with the host stack on it, removed afterwards."""
    _sh("ip", "tuntap", "add", IFNAME, "mode", "tap")
    _sh("ip", "addr", "add", f"{HOST_IPV4}/24", "dev", IFNAME)
    _sh("ip", "link", "set", IFNAME, "up")
    conf.ifaces.reload()
    yield Link(IFNAME)
    _sh("ip", "link", "del", IFNAME, check=False)


@pytest.fixture
def link2():
    """The host end of a second link, removed afterwards."""
    _sh("ip", "tuntap", "add", IFNAME2, "mode", "tap")
    _sh("ip", "addr", "add", f"{HOST2_IPV4}/24", "dev", IFNAME2)
    _sh("ip", "link", "set", IFNAME2, "up")
    conf.ifaces.reload()
    yield Link(IFNAME2)
    _sh("ip", "link", "del", IFNAME2, check=False)


class Link:
    def __init__(self, ifname):
        self.ifname = ifname
        self.mac = get_if_hwaddr(ifname)

    def ll(self):
        """The host's link-local address, once it has one."""
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            out = _sh(
                "ip", "-6", "-o", "addr", "show", "dev", self.ifname, "scope", "link"
            ).stdout
            m = re.search(r"inet6 (fe80::[0-9a-f:]+)/64", out)
            if m and "tentative" not in out:
                return m.group(1)
            time.sleep(0.1)
        raise TimeoutError("host link-local address")

    def sniff(self, **kwargs):
        s = AsyncSniffer(iface=self.ifname, **kwargs)
        s.start()
        time.sleep(0.3)
        return s


class Dut:
    """The stack under test: a native build on the TAP interfaces."""

    def __init__(self, exe, *ifnames, serial=None):
        self._cond = threading.Condition()
        self.log = []
        self.addrs = None
        self.proc = subprocess.Popen(
            [str(exe)]
            + [arg for ifname in ifnames for arg in ("-e", ifname)]
            + (["-s", str(serial)] if serial else []),
            stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            cwd=exe.parent,
        )
        threading.Thread(target=self._read, daemon=True).start()

    def _read(self):
        for line in self.proc.stdout:
            line = line.rstrip("\n")
            with self._cond:
                self.log.append(line)
                m = re.search(r"net: ipv6(.*)$", line)
                if m:
                    self.addrs = [_compress(a) for a in m.group(1).split()]
                self._cond.notify_all()

    def _wait(self, check, timeout, what):
        with self._cond:
            if not self._cond.wait_for(check, timeout):
                raise TimeoutError(f"{what} not seen; console:\n" + "\n".join(self.log))
            return check()

    def expect(self, pattern, timeout=10):
        """Waits for a console line matching ``pattern``, returning its match."""
        return self._wait(
            lambda: next(filter(None, (re.search(pattern, l) for l in self.log)), None),
            timeout,
            repr(pattern),
        )

    def ipv6(self, want=lambda addrs: len(addrs) > 0, timeout=10):
        """Waits for the IPv6 addresses to satisfy ``want``, returning them."""
        return self._wait(
            lambda: self.addrs if self.addrs is not None and want(self.addrs) else None,
            timeout,
            "IPv6 addresses",
        )

    def stop(self):
        self.proc.terminate()
        try:
            self.proc.wait(timeout=5)
        except subprocess.TimeoutExpired:
            self.proc.kill()
        assert self.proc.returncode in (0, -15), f"exited with {self.proc.returncode}"


def _compress(addr):
    return str(ipaddress.IPv6Address(addr))


@pytest.fixture
def start_dut(firmware, link):
    """Starts the stack under test, for tests that set up the link first."""
    started = []

    def start():
        d = Dut(firmware, link.ifname)
        started.append(d)
        d.expect(r"net: ipv4 ")
        # The link-local address comes once the link is up
        d.ipv6()
        return d

    yield start
    for d in started:
        d.stop()


@pytest.fixture
def dut(start_dut):
    return start_dut()


@pytest.fixture
def dut2(firmware, link, link2):
    """The stack under test on both links: configured on the first, up on the second."""
    d = Dut(firmware, link.ifname, link2.ifname)
    d.expect(r"net: ipv4 ")
    d.ipv6()
    d.expect(r"net: if2 up .* ipv6 fe80:")
    yield d
    d.stop()


@pytest.fixture
def names(dut, link):
    """DNS on the host for the test names, which the stack is told to use."""
    p = subprocess.Popen(
        [
            "dnsmasq",
            "--no-daemon",
            "--conf-file=/dev/null",
            f"--interface={link.ifname}",
            "--bind-dynamic",
            "--except-interface=lo",
            "--no-resolv",
            "--no-hosts",
            f"--address=/{SERVER}/{HOST_IPV4}",
            f"--address=/{DUAL}/{HOST_IPV4}",
            f"--address=/{DUAL}/{link.ll()}",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(0.5)
    udp().sendto(b"dns", (DUT_IPV4, ECHO))
    dut.expect(r"net: dns 0")
    yield
    p.terminate()
    p.wait()


@pytest.fixture
def chrony(link, tmp_path):
    """An NTP server on the host, serving its clock without touching it."""
    conf = tmp_path / "chrony.conf"
    conf.write_text(
        "local stratum 8\n"
        "allow all\n"
        "cmdport 0\n"
        f"pidfile {tmp_path / 'chronyd.pid'}\n"
        f"driftfile {tmp_path / 'drift'}\n"
    )
    p = subprocess.Popen(
        ["chronyd", "-d", "-x", "-f", str(conf)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(1)
    yield p
    p.terminate()
    p.wait()


def udp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(15)
    return s


def send_creds(u, ca=None, cert=None, key=None):
    """Hands the stack certificates and a key, replacing those it had."""
    # Datagrams sent while the host looks up the link address may arrive in another order
    u.sendto(b"echo", (DUT_IPV4, ECHO))
    assert u.recvfrom(16)[0] == b"echo"
    u.sendto(b"tlsclear", (DUT_IPV4, ECHO))
    for what, obj in (("ca", ca), ("cert", cert), ("key", key)):
        if obj is not None:
            data = pem(obj)
            for i in range(0, len(data), 1024):
                u.sendto(
                    b"tlsput " + what.encode() + b" " + data[i : i + 1024],
                    (DUT_IPV4, ECHO),
                )


@pytest.fixture
def clock(dut, chrony):
    """The wall clock of the stack, set from the host's over NTP."""
    u = udp()
    u.sendto(b"sntp", (DUT_IPV4, ECHO))
    assert u.recvfrom(128)[0].split()[0] == b"0"


@pytest.fixture(scope="module", params=["ec", "rsa"])
def pki(request):
    return Pki(request.param)


def run(*cmd, check=True):
    return _sh(*cmd, check=check)
