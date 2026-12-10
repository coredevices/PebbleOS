# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The PPP link, to the host's PPP daemon over a pair of pseudo-terminals."""

import fcntl
import os
import re
import socket
import stat
import struct
import subprocess
import termios
import time

import pytest
from conftest import DUT_IPV4, ECHO, Dut, run, udp

HOST = "10.64.64.1"
DUT = "10.64.64.2"
DNS = "10.64.64.53"
IFNAME = "ppp7"
N_PPP = 3


def _cmd(text):
    u = udp()
    u.sendto(text.encode(), (DUT_IPV4, ECHO))
    return u.recvfrom(128)[0].decode()


class Peer:
    """The host's daemon on its end of the line."""

    def __init__(self, tty, *options):
        self.args = [
            "pppd",
            str(tty),
            "115200",
            "nodetach",
            "local",
            "nocrtscts",
            "noccp",
            "nodefaultroute",
            "unit",
            IFNAME[3:],
            f"{HOST}:{DUT}",
            "ms-dns",
            DNS,
            "+ipv6",
            *options,
        ]
        self.proc = None

    def start(self, *options):
        self.proc = subprocess.Popen(
            self.args + list(options),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
        )

    def stop_output(self):
        """What the daemon, which ended by itself, said."""
        out = self.proc.communicate(timeout=10)[0]
        self.proc = None
        return out

    def stop(self):
        if self.proc is None:
            return ""
        self.proc.terminate()
        try:
            out = self.proc.communicate(timeout=10)[0]
        except subprocess.TimeoutExpired:
            self.proc.kill()
            out = self.proc.communicate()[0]
        self.proc = None
        return out


@pytest.fixture
def line(tmp_path):
    """Both ends of a serial line."""
    if not os.path.exists("/dev/ppp"):
        run("mknod", "/dev/ppp", "c", "108", "0", check=False)
    try:
        os.close(os.open("/dev/ppp", os.O_RDWR))
        pty = os.openpty()
        try:
            fcntl.ioctl(pty[1], termios.TIOCSETD, struct.pack("i", N_PPP))
        finally:
            os.close(pty[0])
            os.close(pty[1])
    except OSError:
        pytest.skip("no PPP driver on this host")

    ends = (tmp_path / "dut", tmp_path / "host")
    proc = subprocess.Popen(
        ["socat", *(f"pty,raw,echo=0,link={end}" for end in ends)],
        stderr=subprocess.DEVNULL,
    )
    deadline = time.monotonic() + 5
    while not all(end.exists() for end in ends):
        assert time.monotonic() < deadline, "no line"
        time.sleep(0.05)
    assert stat.S_ISCHR(ends[0].stat().st_mode)
    yield ends
    proc.terminate()
    proc.wait()


@pytest.fixture
def peer(line):
    p = Peer(line[1], "noauth")
    yield p
    p.stop()


@pytest.fixture
def ppp_dut(firmware, link, line):
    d = Dut(firmware, link.ifname, serial=line[0])
    d.expect(r"net: ipv4 ")
    d.ipv6()
    yield d
    d.stop()


def _up(dut, since=0):
    """Waits for the link to have its addresses, returning its index and link-local address."""
    pattern = rf"net: if(\d) up ipv4 {re.escape(DUT)}/32 ipv6 (fe80:\S+)"

    def check():
        return next(
            filter(None, (re.search(pattern, l) for l in dut.log[since:])), None
        )

    m = dut._wait(check, 20, "PPP link")
    return int(m.group(1)), m.group(2)


def _echo4(payload):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(5)
    s.sendto(payload, (DUT, ECHO))
    return s.recvfrom(4096)[0]


def test_establishes(ppp_dut, peer):
    peer.start()
    assert _cmd("ppp start") == "ppp 0"
    assert _cmd("ppp start") == "ppp -114"
    n, ll = _up(ppp_dut)

    # Its configuration is the peer's to give
    assert _cmd(f"dhcp {n}") == "dhcp -95"
    assert _cmd(f"ipv4 {n} 10.1.1.1/24") == "ipv4 -95"

    run("ping", "-c", "3", "-i", "0.2", "-W", "2", DUT)
    run("ping", "-6", "-c", "3", "-i", "0.2", "-W", "2", f"{ll}%{IFNAME}")
    for size in (0, 1, 512, 1472):
        payload = bytes(i % 256 for i in range(size))
        assert _echo4(payload) == payload


def test_bytes_that_need_escaping(ppp_dut, peer):
    peer.start()
    assert _cmd("ppp start") == "ppp 0"
    _up(ppp_dut)

    # Every byte value, the flag and the escape among them, both ways
    payload = bytes(range(256)) * 4 + b"\x7e\x7d" * 100
    assert _echo4(payload) == payload


def test_stream(ppp_dut, peer):
    peer.start()
    assert _cmd("ppp start") == "ppp 0"
    _up(ppp_dut)

    data = os.urandom(200_000)
    got = bytearray()
    with socket.create_connection((DUT, ECHO), timeout=10) as s:
        s.settimeout(20)
        sent = 0
        while len(got) < len(data):
            if sent < len(data):
                sent += s.send(data[sent : sent + 4096])
            got += s.recv(65536)
    assert bytes(got) == data


def test_name_server(ppp_dut, peer):
    peer.start()
    assert _cmd("ppp start") == "ppp 0"
    n, _ = _up(ppp_dut)
    # Both links have a way out: the one of the lowest metric is taken
    assert _cmd(f"metric {n} 10") == "metric 0"
    run("ip", "addr", "add", f"{DNS}/32", "dev", "lo")
    try:
        srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        srv.bind((DNS, 53))
        srv.settimeout(10)
        u = udp()
        u.sendto(b"resolve ppp.test 4", (DUT_IPV4, ECHO))
        query, addr = srv.recvfrom(512)
        # The server the peer gave is asked, from the address it gave
        assert addr[0] == DUT
        assert b"\x03ppp\x04test\x00" in query
    finally:
        run("ip", "addr", "del", f"{DNS}/32", "dev", "lo", check=False)


def _secrets(tmp_path, kind):
    path = tmp_path / "secrets"
    path.write_text('"me" * "secret" *\n')
    path.chmod(0o600)
    os.makedirs("/etc/ppp", exist_ok=True)
    os.replace(path, f"/etc/ppp/{kind}-secrets")


@pytest.mark.parametrize("kind", ["pap", "chap"])
def test_authenticates(ppp_dut, line, tmp_path, kind):
    _secrets(tmp_path, kind)
    p = Peer(line[1], "auth", f"require-{kind}")
    p.start()
    try:
        assert _cmd("ppp start me secret") == "ppp 0"
        _up(ppp_dut)
        assert _echo4(b"in") == b"in"
    finally:
        p.stop()


@pytest.mark.parametrize("kind", ["pap", "chap"])
def test_credentials_refused(ppp_dut, line, tmp_path, kind):
    _secrets(tmp_path, kind)
    p = Peer(line[1], "auth", f"require-{kind}")
    p.start()
    try:
        assert _cmd("ppp start me wrong") == "ppp 0"
        p.proc.wait(timeout=15)
        assert re.search(
            r"authentication failed|failed \w+ authentication", p.stop_output()
        )
        assert not any(DUT in l for l in ppp_dut.log)
    finally:
        p.stop()


def test_challenged_again(ppp_dut, line, tmp_path):
    _secrets(tmp_path, "chap")
    p = Peer(line[1], "auth", "require-chap", "chap-interval", "2")
    p.start()
    try:
        assert _cmd("ppp start me secret") == "ppp 0"
        _up(ppp_dut)
        # Through a few more challenges, the link stays
        time.sleep(7)
        assert _echo4(b"still") == b"still"
        assert p.proc.poll() is None
    finally:
        p.stop()


def test_peer_ends_and_returns(ppp_dut, peer):
    peer.start()
    assert _cmd("ppp start") == "ppp 0"
    n, _ = _up(ppp_dut)

    # The peer ends the link: the addresses go
    peer.stop()
    ppp_dut.expect(rf"net: if{n} down ipv4 0\.0\.0\.0/")
    since = len(ppp_dut.log)

    # And it is established again once the peer is back
    peer.start()
    _up(ppp_dut, since)
    assert _echo4(b"again") == b"again"


def test_peer_goes_silent(ppp_dut, peer):
    peer.start()
    assert _cmd("ppp start") == "ppp 0"
    n, _ = _up(ppp_dut)

    # Killed, the peer says nothing: the echo requests tell
    peer.proc.kill()
    peer.proc.wait()
    peer.proc = None
    ppp_dut.expect(rf"net: if{n} down ipv4 0\.0\.0\.0/", timeout=45)


def test_stop(ppp_dut, peer):
    peer.start()
    assert _cmd("ppp start") == "ppp 0"
    n, _ = _up(ppp_dut)

    assert _cmd("ppp stop") == "ppp 0"
    ppp_dut.expect(rf"net: if{n} down ipv4 0\.0\.0\.0/")
    # The peer was told
    peer.proc.wait(timeout=10)
    assert "LCP terminated by peer" in peer.stop_output()
    assert _cmd("ppp stop") == "ppp -114"
