# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Multicast DNS: the responder found, resolved and browsed by another implementation, legacy
queriers answered, and names given up to hosts that have them."""

import ipaddress
import socket
import time

import pytest
from conftest import DUT_IPV4, HOST_IPV4
from scapy.all import DNS, DNSQR, DNSRR, IP, UDP, Ether, sendp
from zeroconf import IPVersion, ServiceBrowser, ServiceInfo, Zeroconf

ECHO = 7
HOST = "pebble"
SERVICE = "_http._tcp.local."
INSTANCE = f"PebbleOS test.{SERVICE}"


def _cmd(cmd):
    u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    u.settimeout(5)
    u.sendto(cmd.encode(), (DUT_IPV4, ECHO))
    data = u.recv(256).decode()
    u.close()
    return data


@pytest.fixture
def zc(link):
    z = Zeroconf(interfaces=[HOST_IPV4], ip_version=IPVersion.V4Only)
    yield z
    z.close()


def _legacy(name, qtype, family=socket.AF_INET, ifname=None):
    """A one-shot query from a port other than 5353: answered by unicast, with its ID."""
    s = socket.socket(family, socket.SOCK_DGRAM)
    s.settimeout(3)
    if family == socket.AF_INET:
        s.setsockopt(
            socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(HOST_IPV4)
        )
        group = ("224.0.0.251", 5353)
    else:
        idx = socket.if_nametoindex(ifname)
        s.setsockopt(socket.IPPROTO_IPV6, socket.IPV6_MULTICAST_IF, idx)
        group = ("ff02::fb", 5353, 0, idx)
    s.sendto(bytes(DNS(id=0x1234, rd=0, qd=DNSQR(qname=name, qtype=qtype))), group)
    data, src = s.recvfrom(1500)
    s.close()
    return DNS(data), src


def _started(host=HOST):
    assert _cmd(f"mdns {host}") == "0"
    # Probed and announced
    time.sleep(2)


def test_resolve_service(dut, zc):
    _started()
    info = zc.get_service_info(SERVICE, INSTANCE, timeout=5000)
    assert info is not None
    assert info.server == f"{HOST}.local."
    assert info.port == 8080
    assert info.properties == {b"path": b"/"}
    assert DUT_IPV4 in info.parsed_addresses(IPVersion.V4Only)


def test_browse(dut, zc):
    _started()
    found = []

    class Listener:
        def add_service(self, zc, type_, name):
            found.append(name)

        def remove_service(self, zc, type_, name):
            pass

        def update_service(self, zc, type_, name):
            pass

    browser = ServiceBrowser(zc, SERVICE, Listener())
    deadline = time.monotonic() + 5
    while not found and time.monotonic() < deadline:
        time.sleep(0.1)
    browser.cancel()
    assert found == [INSTANCE]


def test_legacy_query(dut, link):
    _started()
    resp, src = _legacy(f"{HOST}.local", "A")
    assert src[0] == DUT_IPV4
    assert resp.id == 0x1234 and resp.qr == 1 and resp.qdcount == 1
    answers = [resp.an[i] for i in range(resp.ancount)]
    assert [(a.rdata, a.ttl) for a in answers if a.type == 1] == [(DUT_IPV4, 10)]

    # Over IPv6, from the link-local address
    resp, src = _legacy(f"{HOST}.local", "AAAA", socket.AF_INET6, link.ifname)
    assert ipaddress.IPv6Address(src[0].split("%")[0]).is_link_local
    answers = [resp.an[i] for i in range(resp.ancount)]
    assert any(a.type == 28 for a in answers)

    # Names that are not ours go unanswered
    with pytest.raises(TimeoutError):
        _legacy("other.local", "A")


def test_name_defended(dut, link):
    """A host that has the name answers the probe: the responder takes the next one."""

    def defend(p):
        if (
            p.haslayer(IP)
            and p[IP].src == DUT_IPV4
            and p[DNS].qr == 0
            and p[DNS].nscount > 0
        ):
            sendp(
                Ether(src=link.mac, dst="01:00:5e:00:00:fb")
                / IP(src=HOST_IPV4, dst="224.0.0.251", ttl=255)
                / UDP(sport=5353, dport=5353)
                / DNS(
                    qr=1,
                    aa=1,
                    an=DNSRR(
                        rrname=f"{HOST}.local",
                        type="A",
                        rclass=0x8001,
                        rdata="192.0.2.77",
                    ),
                ),
                iface=link.ifname,
                verbose=False,
            )

    sniffer = link.sniff(
        filter="udp dst port 5353", lfilter=lambda p: p.haslayer(DNS), prn=defend
    )
    _started()
    sniffer.stop()
    time.sleep(1)
    assert _cmd("mdnshost") == f"{HOST}-2"
    resp, _ = _legacy(f"{HOST}-2.local", "A")
    assert resp.an[0].rdata == DUT_IPV4


def test_name_claimed_later(dut, zc):
    """Another host announces other addresses for the name: the responder probes it again, and
    gives it up as that host defends it."""
    _started()
    zc.register_service(
        ServiceInfo(
            "_other._tcp.local.",
            "x._other._tcp.local.",
            port=1,
            server=f"{HOST}.local.",
            addresses=[socket.inet_aton("192.0.2.77")],
        )
    )
    time.sleep(2)
    assert _cmd("mdnshost") == f"{HOST}-2"
