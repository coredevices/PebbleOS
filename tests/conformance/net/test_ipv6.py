# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import ipaddress
import subprocess
import time

from conftest import PREFIX, run
from scapy.all import (
    Ether,
    HBHOptUnknown,
    ICMPv6EchoReply,
    ICMPv6EchoRequest,
    ICMPv6MLQuery2,
    ICMPv6MLReport2,
    ICMPv6ND_NA,
    ICMPv6ND_NS,
    ICMPv6ND_RA,
    ICMPv6NDOptDstLLAddr,
    ICMPv6NDOptPrefixInfo,
    ICMPv6NDOptSrcLLAddr,
    IPv6,
    IPv6ExtHdrFragment,
    IPv6ExtHdrHopByHop,
    IPv6ExtHdrRouting,
    RouterAlert,
    in6_getnsma,
    inet_ntop,
    inet_pton,
    sendp,
    socket,
)

FAKE_MAC = "02:00:00:00:00:66"


def _solicited(addr):
    return inet_ntop(socket.AF_INET6, in6_getnsma(inet_pton(socket.AF_INET6, addr)))


def _ll(addrs):
    return next(a for a in addrs if a.startswith("fe80:"))


def _ping6(dst, ifname, count=3):
    return run(
        "ping",
        "-6",
        "-c",
        str(count),
        "-i",
        "0.2",
        "-W",
        "1",
        f"{dst}%{ifname}",
        check=False,
    )


def _dut_mac(link, addr):
    _ping6(addr, link.ifname, 1)
    out = run("ip", "-6", "neigh", "show", addr, "dev", link.ifname).stdout
    return out.split("lladdr ")[1].split()[0]


def test_link_local(dut, link):
    ll = _ll(dut.ipv6())
    assert ipaddress.IPv6Address(ll) in ipaddress.IPv6Network("fe80::/64")
    assert " 0% packet loss" in _ping6(ll, link.ifname).stdout


def test_dad_joins_then_probes(start_dut, link):
    sniffer = link.sniff(filter="ip6")
    dut = start_dut()
    ll = _ll(dut.ipv6())
    pkts = sniffer.stop()

    ours = [p for p in pkts if p[Ether].src != link.mac]
    mld = next(
        i
        for i, p in enumerate(ours)
        if p.haslayer(ICMPv6MLReport2) and p[IPv6].src == "::"
    )
    ns = next(
        i
        for i, p in enumerate(ours)
        if p.haslayer(ICMPv6ND_NS) and p[IPv6].src == "::" and p[ICMPv6ND_NS].tgt == ll
    )
    assert mld < ns

    report = ours[mld]
    assert report[IPv6].hlim == 1 and report[IPv6].dst == "ff02::16"
    assert report.haslayer(RouterAlert)
    rec = report[ICMPv6MLReport2].records[0]
    assert rec.rtype == 4 and rec.dst == _solicited(ll)

    probe = ours[ns]
    assert probe[IPv6].hlim == 255 and probe[IPv6].dst == _solicited(ll)
    assert not probe.haslayer(ICMPv6NDOptSrcLLAddr)


def test_dad_conflict_picks_another(start_dut, link):
    defended = []

    # The DUT's probe only, not the host's own
    def defend(p):
        if (
            p.haslayer(ICMPv6ND_NS)
            and p[IPv6].src == "::"
            and p[Ether].src != link.mac
            and not defended
        ):
            tgt = p[ICMPv6ND_NS].tgt
            defended.append(tgt)
            sendp(
                Ether(src=FAKE_MAC, dst="33:33:00:00:00:01")
                / IPv6(src=tgt, dst="ff02::1", hlim=255)
                / ICMPv6ND_NA(tgt=tgt, R=0, S=0, O=1)
                / ICMPv6NDOptDstLLAddr(lladdr=FAKE_MAC),
                iface=link.ifname,
            )

    sniffer = link.sniff(filter="icmp6", prn=defend, store=False)
    dut = start_dut()
    ll = _ll(dut.ipv6())
    sniffer.stop()

    assert defended and ll != defended[0]
    assert " 0% packet loss" in _ping6(ll, link.ifname).stdout


def test_slaac_from_router(start_dut, link, tmp_path):
    run("ip", "addr", "add", f"{PREFIX}1/64", "dev", link.ifname)
    conf = tmp_path / "radvd.conf"
    conf.write_text(
        f"interface {link.ifname} {{\n"
        "  AdvSendAdvert on;\n  MinRtrAdvInterval 3;\n  MaxRtrAdvInterval 4;\n"
        f"  prefix {PREFIX}/64 {{ AdvOnLink on; AdvAutonomous on; }};\n}};\n"
    )
    radvd = subprocess.Popen(
        [
            "radvd",
            "-n",
            "-C",
            str(conf),
            "-p",
            str(tmp_path / "radvd.pid"),
            "-m",
            "stderr",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    try:
        dut = start_dut()
        net = ipaddress.IPv6Network(f"{PREFIX}/64")
        addrs = dut.ipv6(
            lambda a: any(ipaddress.IPv6Address(x) in net for x in a), timeout=15
        )
        glob = next(a for a in addrs if ipaddress.IPv6Address(a) in net)
        out = run(
            "ping", "-6", "-c", "3", "-i", "0.2", "-W", "1", glob, check=False
        ).stdout
        assert " 0% packet loss" in out
    finally:
        radvd.terminate()
        radvd.wait()


def _ra(link, src, hlim=255):
    return (
        Ether(src=link.mac, dst="33:33:00:00:00:01")
        / IPv6(src=src, dst="ff02::1", hlim=hlim)
        / ICMPv6ND_RA(routerlifetime=1800)
        / ICMPv6NDOptSrcLLAddr(lladdr=link.mac)
        / ICMPv6NDOptPrefixInfo(
            prefix=PREFIX,
            prefixlen=64,
            L=1,
            A=1,
            validlifetime=3600,
            preferredlifetime=1800,
        )
    )


def test_ra_checks(dut, link):
    dut.ipv6()
    host = link.ll()
    sendp(_ra(link, "2001:db8:9::1"), iface=link.ifname)
    sendp(_ra(link, host, hlim=64), iface=link.ifname)
    time.sleep(3)
    assert all(a.startswith("fe80:") for a in dut.addrs)

    sendp(_ra(link, host), iface=link.ifname)
    net = ipaddress.IPv6Network(f"{PREFIX}/64")
    dut.ipv6(lambda a: any(ipaddress.IPv6Address(x) in net for x in a), timeout=5)


def test_unsolicited_na_ignored(dut, link):
    ll = _ll(dut.ipv6())
    host = link.ll()
    assert " 0% packet loss" in _ping6(ll, link.ifname, 1).stdout

    sendp(
        Ether(src=FAKE_MAC, dst="33:33:00:00:00:01")
        / IPv6(src=host, dst="ff02::1", hlim=255)
        / ICMPv6ND_NA(tgt=host, R=0, S=0, O=1)
        / ICMPv6NDOptDstLLAddr(lladdr=FAKE_MAC),
        iface=link.ifname,
    )

    sniffer = link.sniff(lfilter=lambda p: p.haslayer(ICMPv6EchoReply))
    _ping6(ll, link.ifname)
    replies = sniffer.stop()
    assert replies and all(p[Ether].dst == link.mac for p in replies)


def _echo(link, dst_mac, src, dst, *ext, seq=1):
    pkt = Ether(src=link.mac, dst=dst_mac) / IPv6(src=src, dst=dst)
    for e in ext:
        pkt = pkt / e
    return pkt / ICMPv6EchoRequest(id=0x77, seq=seq)


def test_extension_headers(dut, link):
    ll = _ll(dut.ipv6())
    host = link.ll()
    mac = _dut_mac(link, ll)

    seq = iter(range(1, 100))

    # Matched by hand: replies carry none of the extension headers
    def answered(*ext):
        n = next(seq)
        sniffer = link.sniff(
            lfilter=lambda p: (
                p.haslayer(ICMPv6EchoReply) and p[ICMPv6EchoReply].seq == n
            )
        )
        sendp(_echo(link, mac, host, ll, *ext, seq=n), iface=link.ifname)
        time.sleep(0.5)
        return len(sniffer.stop()) > 0

    assert answered()
    assert answered(
        IPv6ExtHdrHopByHop(options=[HBHOptUnknown(otype=0x1E, optdata=b"ab")])
    )
    assert not answered(
        IPv6ExtHdrHopByHop(options=[HBHOptUnknown(otype=0x5E, optdata=b"ab")])
    )
    assert not answered(IPv6ExtHdrRouting(addresses=["2001:db8::1"], segleft=1))
    assert not answered(IPv6ExtHdrFragment(m=0, offset=0, id=1))
    assert not answered(*[IPv6ExtHdrHopByHop()] + [IPv6ExtHdrRouting(segleft=0)] * 5)


def test_multicast_echo_ignored(dut, link):
    dut.ipv6()
    host = link.ll()
    req = _echo(link, "33:33:00:00:00:01", host, "ff02::1")
    sniffer = link.sniff(
        lfilter=lambda p: p.haslayer(ICMPv6EchoReply) and p[IPv6].src != host
    )
    sendp(req, iface=link.ifname)
    time.sleep(1)
    assert not sniffer.stop()


def test_mld_query_answered(dut, link):
    ll = _ll(dut.ipv6())
    host = link.ll()
    query = (
        Ether(src=link.mac, dst="33:33:00:00:00:01")
        / IPv6(src=host, dst="ff02::1", hlim=1)
        / IPv6ExtHdrHopByHop(options=[RouterAlert()])
        / ICMPv6MLQuery2()
    )
    sniffer = link.sniff(
        lfilter=lambda p: p.haslayer(ICMPv6MLReport2) and p[IPv6].src == ll
    )
    sendp(query, iface=link.ifname)
    time.sleep(2.5)
    reports = sniffer.stop()
    assert len(reports) == 1
    rec = reports[0][ICMPv6MLReport2].records[0]
    assert rec.rtype == 2 and rec.dst == _solicited(ll)
