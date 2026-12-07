# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Multicast: groups joined and left, reported with IGMP and MLD, datagrams to them taken and
sent."""

import socket
import struct
import time

import pytest
from conftest import DUT_IPV4, HOST_IPV4
from scapy.all import IP, UDP, Ether, IPv6, Raw, sendp

ECHO = 7
GROUP4 = "239.1.2.3"
GROUP6 = "ff02::1:3"
IGMP = 2


def _cmd(cmd):
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.settimeout(5)
    u.sendto(cmd.encode(), (DUT_IPV4, ECHO))
    ret = int(u.recv(256))
    u.close()
    return ret


def _sock4():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(1)
    s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(HOST_IPV4))
    return s


def _igmp(pkts):
    """The IGMP messages the stack sent, as (type, payload) pairs."""
    return [
        (bytes(p[IP].payload)[0], bytes(p[IP].payload))
        for p in pkts
        if p.haslayer(IP) and p[IP].src == DUT_IPV4 and p[IP].proto == IGMP
    ]


def _v3_records(msg):
    n = struct.unpack(">H", msg[6:8])[0]
    return [
        (msg[8 + i * 8], socket.inet_ntoa(msg[8 + i * 8 + 4 : 8 + i * 8 + 8]))
        for i in range(n)
    ]


def _query(link, v2=False):
    """An IGMP general query from the host, as a router would send it."""
    q = bytearray(
        b"\x11\x64\x00\x00\x00\x00\x00\x00" + (b"" if v2 else b"\x02\x7d\x00\x00")
    )
    s = sum(struct.unpack(f">{len(q) // 2}H", q))
    s = (s & 0xFFFF) + (s >> 16)
    q[2:4] = struct.pack(">H", ~s & 0xFFFF)
    sendp(
        Ether(src=link.mac, dst="01:00:5e:00:00:01")
        / IP(
            src=HOST_IPV4,
            dst="224.0.0.1",
            ttl=1,
            proto=IGMP,
            options=b"\x94\x04\x00\x00",
        )
        / Raw(bytes(q)),
        iface=link.ifname,
    )


def test_join_ipv4(dut, link):
    s = _sock4()

    sniffer = link.sniff(filter="igmp")
    assert _cmd(f"join {GROUP4}") == 0
    time.sleep(1.5)
    reports = _igmp(sniffer.stop())

    # Reported twice, as a change to exclude no source, to the IGMPv3 routers
    assert len(reports) == 2
    assert all(t == 0x22 and _v3_records(m) == [(4, GROUP4)] for t, m in reports)

    s.sendto(b"to the group", (GROUP4, ECHO))
    data, src = s.recvfrom(256)
    assert data == b"to the group" and src[0] == DUT_IPV4

    # Another group is not taken, nor answered with an error
    s.sendto(b"other", ("239.1.2.4", ECHO))
    with pytest.raises(TimeoutError):
        s.recvfrom(256)

    sniffer = link.sniff(filter="igmp")
    assert _cmd(f"leave {GROUP4}") == 0
    time.sleep(0.5)
    reports = _igmp(sniffer.stop())
    assert [_v3_records(m) for _, m in reports] == [[(3, GROUP4)]]

    s.sendto(b"left", (GROUP4, ECHO))
    with pytest.raises(TimeoutError):
        s.recvfrom(256)

    assert _cmd(f"leave {GROUP4}") == -99  # EADDRNOTAVAIL
    assert _cmd("join 192.0.2.9") == -22  # EINVAL


def test_query(dut, link):
    assert _cmd(f"join {GROUP4}") == 0
    assert _cmd("join 239.0.0.9") == 0
    time.sleep(1.5)

    sniffer = link.sniff(filter="igmp")
    _query(link)
    time.sleep(1.5)
    reports = _igmp(sniffer.stop())
    assert len(reports) == 1
    assert sorted(_v3_records(reports[0][1])) == [(2, "239.0.0.9"), (2, GROUP4)]

    # Older routers are answered in their version, a report per group
    sniffer = link.sniff(filter="igmp")
    _query(link, v2=True)
    time.sleep(1.5)
    reports = _igmp(sniffer.stop())
    assert all(t == 0x16 for t, _ in reports)
    assert sorted(socket.inet_ntoa(m[4:8]) for _, m in reports) == ["239.0.0.9", GROUP4]


def test_send_to_group(dut, link):
    r = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    r.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    r.bind(("", 5000))
    r.setsockopt(
        socket.IPPROTO_IP,
        socket.IP_ADD_MEMBERSHIP,
        socket.inet_aton(GROUP4) + socket.inet_aton(HOST_IPV4),
    )
    r.settimeout(5)

    sniffer = link.sniff(filter=f"udp and dst host {GROUP4}")
    assert _cmd(f"mcast {GROUP4} 5000 hello") == 5
    data, src = r.recvfrom(256)
    pkts = sniffer.stop()

    assert data == b"hello" and src[0] == DUT_IPV4
    # To the group's MAC address, and kept on the link
    assert pkts[0][Ether].dst == "01:00:5e:01:02:03"
    assert pkts[0][IP].ttl == 1


def test_join_ipv6(dut, link):
    ll = next(a for a in dut.ipv6() if a.startswith("fe80:"))
    idx = socket.if_nametoindex(link.ifname)
    s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
    s.settimeout(1)
    s.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_MULTICAST_IF, idx)

    # MLD comes after a hop-by-hop header, which the icmp6 filter does not look past
    sniffer = link.sniff(filter="ip6")
    assert _cmd(f"join {GROUP6}") == 0
    time.sleep(1.5)
    pkts = sniffer.stop()
    reports = [
        bytes(p[IPv6])[48:]
        for p in pkts
        if p.haslayer(IPv6) and p[IPv6].src == ll and p[IPv6].dst == "ff02::16"
    ]
    group = socket.inet_pton(socket.AF_INET6, GROUP6)
    assert (
        sum(1 for m in reports if m[0] == 143 and m[8] == 4 and m[12:28] == group) == 2
    )

    s.sendto(b"to the group", (GROUP6, ECHO, 0, idx))
    data, src = s.recvfrom(256)
    assert data == b"to the group" and src[0].split("%")[0] == ll

    assert _cmd(f"leave {GROUP6}") == 0
    s.sendto(b"left", (GROUP6, ECHO, 0, idx))
    with pytest.raises(TimeoutError):
        s.recvfrom(256)


def test_udp_to_group_not_answered_with_errors(dut, link):
    sniffer = link.sniff(filter="icmp")
    sendp(
        Ether(src=link.mac, dst="01:00:5e:00:00:01")
        / IP(src=HOST_IPV4, dst="224.0.0.1", ttl=1)
        / UDP(sport=5000, dport=9),
        iface=link.ifname,
    )
    time.sleep(0.5)
    assert not [p for p in sniffer.stop() if p.haslayer(IP) and p[IP].src == DUT_IPV4]
