# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The BSD socket API: services of the test application written for it alone."""

import os
import socket
import threading
import time

import pytest
from conftest import DUAL, DUT_IPV4, HOST_IPV4, SERVER, udp

PORT = 5007
QUIET_S = 0.3


def _ll(dut):
    return next(a for a in dut.ipv6() if a.startswith("fe80:"))


def _connect(dut, link, family):
    s = socket.socket(family, socket.SOCK_STREAM)
    s.settimeout(5)
    if family == socket.AF_INET:
        s.connect((DUT_IPV4, PORT))
    else:
        s.connect((_ll(dut), PORT, 0, socket.if_nametoindex(link.ifname)))
    return s


def _recv_exactly(s, n):
    out = bytearray()
    while len(out) < n:
        chunk = s.recv(n - len(out))
        if not chunk:
            break
        out += chunk
    return bytes(out)


def _echo(s, payload):
    t = threading.Thread(target=s.sendall, args=(payload,))
    t.start()
    data = _recv_exactly(s, len(payload))
    t.join()
    return data


def _command(text):
    u = udp()
    u.sendto(text.encode(), (DUT_IPV4, PORT))
    return u.recvfrom(1024)[0].decode()


@pytest.fixture
def server(link):
    """A service on the host that answers what it gets in upper case, until its end."""
    listener = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    listener.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    listener.bind((HOST_IPV4, 0))
    listener.listen(4)
    quiet = threading.Event()
    kept = []

    def serve():
        while True:
            try:
                conn, _ = listener.accept()
            except OSError:
                return
            if quiet.is_set():
                kept.append(conn)
                continue
            data = bytearray()
            while chunk := conn.recv(1024):
                data += chunk
            conn.sendall(bytes(data).upper())
            conn.close()

    threading.Thread(target=serve, daemon=True).start()
    yield listener.getsockname()[1], quiet
    listener.close()
    for conn in kept:
        conn.close()


def test_datagrams(dut):
    u = udp()
    for payload in (b"hello", os.urandom(400)):
        u.sendto(payload, (DUT_IPV4, PORT))
        assert u.recvfrom(1024)[0] == payload


@pytest.mark.parametrize("family", [socket.AF_INET, socket.AF_INET6])
def test_stream(dut, link, family):
    s = _connect(dut, link, family)
    assert _echo(s, b"hello") == b"hello"
    payload = os.urandom(1 << 18)
    assert _echo(s, payload) == payload
    s.close()


def test_streams_at_once(dut, link):
    a = _connect(dut, link, socket.AF_INET)
    b = _connect(dut, link, socket.AF_INET6)
    assert _echo(b, b"second") == b"second"
    assert _echo(a, b"first") == b"first"
    a.close()
    # The place of one that ended is taken again
    c = _connect(dut, link, socket.AF_INET)
    assert _echo(c, b"third") == b"third"
    assert _echo(b, b"still") == b"still"
    b.close()
    c.close()


@pytest.mark.parametrize("how", ["connect", "nbconnect"])
def test_connects(dut, server, how):
    port, _ = server
    assert (
        _command(f"{how} {HOST_IPV4} {port} hello there")
        == f"ok {HOST_IPV4} HELLO THERE"
    )


@pytest.mark.parametrize("how", ["connect", "nbconnect"])
def test_connection_refused(dut, link, how):
    assert _command(f"{how} {HOST_IPV4} 9 x") == "error Connection refused"


@pytest.mark.parametrize("name", [SERVER, DUAL])
def test_connects_by_name(dut, names, server, name):
    port, _ = server
    assert _command(f"connect {name} {port} by name") == f"ok {HOST_IPV4} BY NAME"


def test_name_unknown(dut, names):
    # The server may refuse a name it does not have
    assert _command("connect nowhere.test 80 x") in (
        "gai Name or service not known",
        "gai Name resolution failed",
    )
    assert _command("connect server.test http x") == "gai Service not supported"


def test_receive_times_out(dut, server):
    port, quiet = server
    quiet.set()
    t0 = time.monotonic()
    assert _command(f"quiet {HOST_IPV4} {port}") == "quiet -1 EAGAIN"
    # A tick-based wait may end up to one tick early
    assert QUIET_S - 0.05 <= time.monotonic() - t0 < QUIET_S + 2
