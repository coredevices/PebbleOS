# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import socket
import time

import pytest
from conftest import DUT_IPV4, HOST_IPV4, run
from scapy.all import IP, UDP, Ether, IPv6, Raw, sendp

ECHO = 7


def _ll(dut):
    return next(a for a in dut.ipv6() if a.startswith("fe80:"))


def _sock4():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(1)
    return s


def _sock6(link):
    s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
    s.settimeout(1)
    return s


def _addr6(dut, link, port=ECHO):
    return (_ll(dut), port, 0, socket.if_nametoindex(link.ifname))


def _echo(s, addr, payload):
    s.sendto(payload, addr)
    data, _ = s.recvfrom(4096)
    return data


@pytest.mark.parametrize("size", [0, 1, 512, 1472])
def test_echo_ipv4(dut, size):
    payload = bytes(i % 256 for i in range(size))
    assert _echo(_sock4(), (DUT_IPV4, ECHO), payload) == payload


@pytest.mark.parametrize("size", [0, 1, 512, 1452])
def test_echo_ipv6(dut, link, size):
    payload = bytes(i % 256 for i in range(size))
    assert _echo(_sock6(link), _addr6(dut, link), payload) == payload


def test_fragments_not_taken(dut, link):
    s = _sock6(link)
    addr = _addr6(dut, link)
    # Over the link MTU, the host fragments it: the stack takes no fragments
    s.sendto(b"x" * 1453, addr)
    with pytest.raises(TimeoutError):
        s.recvfrom(4096)
    assert _echo(s, addr, b"after") == b"after"


def test_port_unreachable(dut, link):
    s4 = _sock4()
    s4.connect((DUT_IPV4, 9))
    s4.send(b"anyone?")
    with pytest.raises(ConnectionRefusedError):
        s4.recv(4096)

    s6 = _sock6(link)
    s6.connect(_addr6(dut, link, 9))
    s6.send(b"anyone?")
    with pytest.raises(ConnectionRefusedError):
        s6.recv(4096)


def _dut_mac(link):
    run("ping", "-c", "1", "-W", "1", DUT_IPV4)
    out = run("ip", "neigh", "show", DUT_IPV4, "dev", link.ifname).stdout
    return out.split("lladdr ")[1].split()[0]


def _replies(link, send, port):
    sniffer = link.sniff(lfilter=lambda p: p.haslayer(UDP) and p[UDP].dport == port)
    send()
    time.sleep(0.5)
    return len(sniffer.stop())


def test_checksums(dut, link):
    mac = _dut_mac(link)
    ll = _ll(dut)
    host_ll = link.ll()

    def v4(sport, chksum):
        pkt = (
            Ether(src=link.mac, dst=mac)
            / IP(src=HOST_IPV4, dst=DUT_IPV4)
            / UDP(sport=sport, dport=ECHO, chksum=chksum)
            / Raw(b"check")
        )
        return lambda: sendp(pkt, iface=link.ifname)

    def v6(sport, chksum):
        pkt = (
            Ether(src=link.mac, dst=mac)
            / IPv6(src=host_ll, dst=ll)
            / UDP(sport=sport, dport=ECHO, chksum=chksum)
            / Raw(b"check")
        )
        return lambda: sendp(pkt, iface=link.ifname)

    # Right, none (IPv4 only) and wrong checksums
    assert _replies(link, v4(40001, None), 40001) == 1
    assert _replies(link, v4(40002, 0), 40002) == 1
    assert _replies(link, v4(40003, 0x1234), 40003) == 0
    assert _replies(link, v6(40004, None), 40004) == 1
    assert _replies(link, v6(40005, 0), 40005) == 0
    assert _replies(link, v6(40006, 0x1234), 40006) == 0


def test_length_must_match(dut, link):
    mac = _dut_mac(link)
    pkt = (
        Ether(src=link.mac, dst=mac)
        / IP(src=HOST_IPV4, dst=DUT_IPV4)
        / UDP(sport=40010, dport=ECHO, len=8 + 3)
        / Raw(b"check")
    )
    assert _replies(link, lambda: sendp(pkt, iface=link.ifname), 40010) == 0


def test_flood_survives(dut, link):
    s = _sock4()
    for i in range(5000):
        s.sendto(b"%d" % i, (DUT_IPV4, ECHO))
    # Whatever came back, the service still answers
    s.settimeout(0.2)
    try:
        while s.recvfrom(4096):
            pass
    except TimeoutError:
        pass
    s.settimeout(1)
    assert _echo(s, (DUT_IPV4, ECHO), b"still here") == b"still here"
