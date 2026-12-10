# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import random
import socket
import struct
import threading
import time

import pytest
from conftest import DUT_IPV4, HOST_IPV4, run
from scapy.all import IP, TCP, Ether, sendp

ECHO = 7


def _ll(dut):
    return next(a for a in dut.ipv6() if a.startswith("fe80:"))


def _addr(dut, link, family, port=ECHO):
    if family == socket.AF_INET:
        return (DUT_IPV4, port)
    return (_ll(dut), port, 0, socket.if_nametoindex(link.ifname))


def _connect(dut, link, family, port=ECHO):
    s = socket.socket(family, socket.SOCK_STREAM)
    s.settimeout(5)
    s.connect(_addr(dut, link, family, port))
    return s


def _dut_mac(link):
    out = run("ip", "neigh", "show", DUT_IPV4, "dev", link.ifname).stdout
    return out.split("lladdr ")[1].split()[0]


def _recv_exactly(s, n):
    out = bytearray()
    while len(out) < n:
        chunk = s.recv(n - len(out))
        if not chunk:
            break
        out += chunk
    return bytes(out)


def _echo(s, payload):
    # Sent from a thread of its own, so that neither end waits on the other's full buffer
    t = threading.Thread(target=s.sendall, args=(payload,))
    t.start()
    data = _recv_exactly(s, len(payload))
    t.join()
    return data


@pytest.mark.parametrize("family", [socket.AF_INET, socket.AF_INET6])
def test_echo(dut, link, family):
    s = _connect(dut, link, family)
    assert _echo(s, b"hello") == b"hello"
    s.close()


@pytest.mark.parametrize("family", [socket.AF_INET, socket.AF_INET6])
def test_bulk(dut, link, family):
    payload = os.urandom(1 << 20)
    s = _connect(dut, link, family)
    t0 = time.monotonic()
    assert _echo(s, payload) == payload
    print(f"1 MiB echoed in {time.monotonic() - t0:.2f} s")
    s.close()


def test_half_close(dut, link):
    s = _connect(dut, link, socket.AF_INET)
    s.sendall(b"before the end")
    s.shutdown(socket.SHUT_WR)
    assert _recv_exactly(s, 14) == b"before the end"
    # Our end of the stream makes the service close its side
    assert s.recv(16) == b""
    s.close()


def test_connections_at_once(dut, link):
    socks = [_connect(dut, link, socket.AF_INET) for _ in range(4)]
    for i, s in enumerate(socks):
        s.sendall(b"conn %d" % i)
    for i, s in enumerate(socks):
        assert _recv_exactly(s, 6) == b"conn %d" % i
    for s in socks:
        s.close()


def test_many_connections_in_turn(dut, link):
    for i in range(40):
        s = _connect(dut, link, socket.AF_INET)
        assert _echo(s, b"%d" % i) == b"%d" % i
        s.close()


def test_closed_port_refused(dut, link):
    for family in (socket.AF_INET, socket.AF_INET6):
        with pytest.raises(ConnectionRefusedError):
            _connect(dut, link, family, 9)


def test_reset_by_host(dut, link):
    s = _connect(dut, link, socket.AF_INET)
    assert _echo(s, b"x") == b"x"
    # Closed with SO_LINGER 0: a reset
    s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
    s.close()
    # The service goes on
    s = _connect(dut, link, socket.AF_INET)
    assert _echo(s, b"y") == b"y"
    s.close()


@pytest.mark.parametrize("family", [socket.AF_INET, socket.AF_INET6])
def test_active_open(dut, link, family):
    srv = socket.socket(family, socket.SOCK_STREAM)
    srv.settimeout(5)
    srv.bind(("", 9000))
    srv.listen(1)
    u = socket.socket(family, socket.SOCK_DGRAM)
    u.sendto(b"connect 9000", _addr(dut, link, family))
    c, _ = srv.accept()
    c.settimeout(5)
    assert _recv_exactly(c, 21) == b"hello from the stack\n"
    # It closes after its greeting
    assert c.recv(16) == b""
    c.close()
    srv.close()
    dut.expect(r"net: connect back 0")


def test_syn_flood_survives(dut, link):
    s = _connect(dut, link, socket.AF_INET)
    s.close()
    mac = _dut_mac(link)
    # Handshakes never finished, from spoofed ports: past the backlog they get cookies
    syns = [
        Ether(src=link.mac, dst=mac)
        / IP(src=HOST_IPV4, dst=DUT_IPV4)
        / TCP(
            sport=random.randint(20000, 30000),
            dport=ECHO,
            flags="S",
            seq=random.getrandbits(32),
        )
        for _ in range(500)
    ]
    sendp(syns, iface=link.ifname)
    s = _connect(dut, link, socket.AF_INET)
    assert _echo(s, b"still here") == b"still here"
    s.close()


def test_blind_reset_ignored(dut, link):
    s = _connect(dut, link, socket.AF_INET)
    sport = s.getsockname()[1]
    mac = _dut_mac(link)
    # Resets at guessed sequence numbers, from the host's own address and port
    rsts = [
        Ether(src=link.mac, dst=mac)
        / IP(src=HOST_IPV4, dst=DUT_IPV4)
        / TCP(sport=sport, dport=ECHO, flags="R", seq=random.getrandbits(32))
        for _ in range(200)
    ]
    sendp(rsts, iface=link.ifname)
    assert _echo(s, b"survived") == b"survived"
    s.close()
