# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The stack on two links: an interface each, what goes by which, and what comes on which."""

import re
import socket
import time

import pytest
from conftest import DUT2_IPV4, DUT_IPV4, ECHO, HOST2_IPV4, HOST_IPV4, run, udp
from scapy.all import IP, UDP

# On neither network: it goes by a gateway
REMOTE = "203.0.113.9"
PORT = 4000


def _cmd(text, addr=DUT_IPV4):
    u = udp()
    u.sendto(text.encode(), (addr, ECHO))
    return u.recvfrom(128)[0].decode()


def _configure(dut2, gateway=None):
    """Gives the second interface its address, and optionally a gateway."""
    cfg = f"ipv4 2 {DUT2_IPV4}/24" + (f" {gateway}" if gateway else "")
    assert _cmd(cfg) == "ipv4 0"
    dut2.expect(rf"net: if2 up ipv4 {re.escape(DUT2_IPV4)}/24")


def _ll2(dut2):
    return dut2.expect(r"net: if2 up .* ipv6 (fe80:\S+)").group(1)


def _sent(link, link2, cmd, dst):
    """The links a datagram to ``dst`` left by when the stack ran ``cmd``."""
    flt = f"udp and dst host {dst} and dst port {PORT}"
    sniffers = [l.sniff(filter=flt) for l in (link, link2)]
    _cmd(cmd)
    time.sleep(1)
    return [
        l.ifname
        for l, s in zip((link, link2), sniffers)
        if any(IP in p and UDP in p for p in s.stop())
    ]


def test_second_interface_comes_up(dut2, link2):
    # With a link-local address of its own, and no IPv4 one yet
    assert _ll2(dut2) != dut2.ipv6()[0]
    _configure(dut2)


def test_each_address_on_its_link(dut2, link2):
    _configure(dut2)
    assert (
        run("ping", "-c", "1", "-W", "2", "-I", link2.ifname, DUT2_IPV4).returncode == 0
    )
    assert _cmd("whoami") == "if 1"
    assert _cmd("whoami", DUT2_IPV4) == "if 2"
    payload = bytes(range(200))
    u = udp()
    u.sendto(payload, (DUT2_IPV4, ECHO))
    assert u.recvfrom(1024)[0] == payload


def test_tcp_on_both_links(dut2, link2):
    _configure(dut2)
    for addr in (DUT_IPV4, DUT2_IPV4):
        with socket.create_connection((addr, ECHO), timeout=5) as c:
            c.sendall(b"over " + addr.encode())
            assert c.recv(100) == b"over " + addr.encode()


def test_route_by_network(dut2, link, link2):
    _configure(dut2)
    assert _sent(link, link2, f"send 0 0 {HOST_IPV4} {PORT}", HOST_IPV4) == [
        link.ifname
    ]
    assert _sent(link, link2, f"send 0 0 {HOST2_IPV4} {PORT}", HOST2_IPV4) == [
        link2.ifname
    ]


def test_gateway_by_metric(dut2, link, link2):
    assert _cmd(f"ipv4 1 {DUT_IPV4}/24 {HOST_IPV4}") == "ipv4 0"
    _configure(dut2, HOST2_IPV4)
    send = f"send 0 0 {REMOTE} {PORT}"
    # Equal metrics: the first interface
    assert _sent(link, link2, send, REMOTE) == [link.ifname]
    assert _cmd("metric 1 200") == "metric 0"
    assert _sent(link, link2, send, REMOTE) == [link2.ifname]
    assert _cmd("metric 2 300") == "metric 0"
    assert _sent(link, link2, send, REMOTE) == [link.ifname]


def test_gateway_of_the_link_that_is_up(dut2, link, link2):
    assert _cmd(f"ipv4 1 {DUT_IPV4}/24 {HOST_IPV4}") == "ipv4 0"
    _configure(dut2, HOST2_IPV4)
    assert _cmd("metric 2 50") == "metric 0"
    send = f"send 0 0 {REMOTE} {PORT}"
    assert _sent(link, link2, send, REMOTE) == [link2.ifname]


def test_socket_kept_to_an_interface(dut2, link, link2):
    assert _cmd(f"ipv4 1 {DUT_IPV4}/24 {HOST_IPV4}") == "ipv4 0"
    _configure(dut2, HOST2_IPV4)
    assert _cmd("metric 2 200") == "metric 0"
    # The other interface has the better gateway
    assert _sent(link, link2, f"send 0 0 {REMOTE} {PORT}", REMOTE) == [link.ifname]
    assert _sent(link, link2, f"send 2 0 {REMOTE} {PORT}", REMOTE) == [link2.ifname]
    assert _sent(link, link2, f"send 1 0 {REMOTE} {PORT}", REMOTE) == [link.ifname]
    assert _cmd(f"send 9 0 {HOST_IPV4} {PORT}") == "send -19"


def test_socket_kept_to_an_interface_without_route(dut2, link, link2):
    _configure(dut2)
    # On the first network, which the second interface has no way to
    assert _cmd(f"send 2 0 {HOST_IPV4} {PORT}") == "send -101"
    assert _sent(link, link2, f"send 2 0 {HOST_IPV4} {PORT}", HOST_IPV4) == []


def test_link_local_by_scope(dut2, link, link2):
    for l, scope in ((link, 1), (link2, 2)):
        s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
        s.settimeout(3)
        s.bind((l.ll(), PORT, 0, socket.if_nametoindex(l.ifname)))
        assert _cmd(f"send 0 {scope} {l.ll()} {PORT}") == "send 14"
        assert s.recvfrom(100)[0] == b"from the stack"
        s.close()


def test_link_local_answered_on_its_link(dut2, link2):
    s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
    s.settimeout(3)
    to = (_ll2(dut2), ECHO, 0, socket.if_nametoindex(link2.ifname))
    s.sendto(b"whoami", to)
    assert s.recvfrom(100)[0] == b"if 2"
    s.sendto(b"echoed on the second link", to)
    assert s.recvfrom(100)[0] == b"echoed on the second link"


@pytest.mark.parametrize("addr", ["127.0.0.1", DUT_IPV4, "::1", "ll"])
def test_loopback(dut, link, addr):
    # Its own addresses answer, and nothing leaves the device
    addr = dut.ipv6()[0] if addr == "ll" else addr
    sniffer = link.sniff(filter="icmp or icmp6[0] == 128 or icmp6[0] == 129")
    assert _cmd(f"ping {addr}") == "ping 0"
    dut.expect(r"net: ping 0")
    assert len(sniffer.stop()) == 0


def test_loopback_not_from_the_link(dut, link):
    # The loopback address is not reached from outside
    run(
        "ip",
        "route",
        "add",
        "127.0.0.1/32",
        "dev",
        link.ifname,
        "table",
        "local",
        check=False,
    )
    out = run("ping", "-c", "1", "-W", "1", "-I", link.ifname, "127.0.0.1", check=False)
    assert out.returncode != 0
