# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Writes the seed inputs of fuzz_net_rx: frames of each protocol the stack takes, as a host and a
router on the link would send them, in the harness's input format."""

import struct
import sys
from pathlib import Path

from scapy.all import (
    ARP,
    ICMP,
    IP,
    TCP,
    UDP,
    Ether,
    ICMPv6EchoRequest,
    ICMPv6MLQuery2,
    ICMPv6ND_NA,
    ICMPv6ND_NS,
    ICMPv6ND_RA,
    ICMPv6NDOptMTU,
    ICMPv6NDOptPrefixInfo,
    ICMPv6NDOptSrcLLAddr,
    IPv6,
    IPv6ExtHdrDestOpt,
    IPv6ExtHdrFragment,
    IPv6ExtHdrHopByHop,
    IPv6ExtHdrRouting,
    RouterAlert,
)

OP_FRAME, OP_FIXED_FRAME, OP_TIME, OP_TCP_FRAME = 0, 1, 2, 3
CFG_TX_CSUM, CFG_LL_READY = 0x01, 0x02

OURS = "02:00:00:00:00:01"
PEER = "02:00:00:00:00:02"
OUR_IP, PEER_IP = "192.0.2.2", "192.0.2.20"
PEER_LL, ROUTER_LL = "fe80::2", "fe80::1"


def frame(pkt, fixed=True):
    data = bytes(pkt)
    return (
        bytes([OP_FIXED_FRAME if fixed else OP_FRAME])
        + struct.pack(">H", len(data))
        + data
    )


def follow(pkt):
    data = bytes(pkt)
    return bytes([OP_TCP_FRAME]) + struct.pack(">H", len(data)) + data


def time(units):
    return bytes([OP_TIME, units])


def mcast(group):
    return Ether(
        src=PEER, dst="33:33:" + ":".join(f"{b:02x}" for b in bytes.fromhex(group)[-4:])
    )


def solicited(tail):
    return "ff02::1:ff" + tail


ARP_REQ = frame(
    Ether(src=PEER, dst="ff:ff:ff:ff:ff:ff")
    / ARP(op=1, hwsrc=PEER, psrc=PEER_IP, pdst=OUR_IP)
)


def tcp4(flags, payload=b"", **kw):
    return (
        Ether(src=PEER, dst=OURS)
        / IP(src=PEER_IP, dst=OUR_IP)
        / TCP(sport=40000, dport=80, flags=flags, window=8192, **kw)
        / payload
    )


SEEDS = {
    "tcp_session": ARP_REQ
    + frame(tcp4("S", seq=1000, options=[("MSS", 1460), ("WScale", 2)]))
    + follow(tcp4("A"))
    + follow(tcp4("PA", b"hello"))
    + time(10)
    + follow(tcp4("A"))
    + follow(tcp4("FA"))
    + follow(tcp4("A"))
    + time(255),
    "tcp_reset": ARP_REQ
    + frame(tcp4("S", seq=1000))
    + follow(tcp4("A"))
    + follow(tcp4("R"))
    + time(100),
    "tcp_closed_port": ARP_REQ
    + frame(
        Ether(src=PEER, dst=OURS)
        / IP(src=PEER_IP, dst=OUR_IP)
        / TCP(sport=40000, dport=81, flags="S", seq=1000)
    ),
    "tcp6_session": frame(
        mcast("ff0200000000000000000001ff000001")
        / IPv6(src=PEER_LL, dst=solicited("00:1"), hlim=255)
        / ICMPv6ND_NS(tgt="fe80::1")
        / ICMPv6NDOptSrcLLAddr(lladdr=PEER)
    )
    + frame(
        Ether(src=PEER, dst=OURS)
        / IPv6(src=PEER_LL, dst="fe80::1")
        / TCP(sport=40000, dport=80, flags="S", seq=1000)
    )
    + follow(
        Ether(src=PEER, dst=OURS)
        / IPv6(src=PEER_LL, dst="fe80::1")
        / TCP(sport=40000, dport=80, flags="A")
    )
    + follow(
        Ether(src=PEER, dst=OURS)
        / IPv6(src=PEER_LL, dst="fe80::1")
        / TCP(sport=40000, dport=80, flags="PA")
        / b"hello"
    ),
    "arp_request": frame(
        Ether(src=PEER, dst="ff:ff:ff:ff:ff:ff")
        / ARP(op=1, hwsrc=PEER, psrc=PEER_IP, pdst=OUR_IP)
    ),
    "ping": frame(
        Ether(src=PEER, dst="ff:ff:ff:ff:ff:ff")
        / ARP(op=1, hwsrc=PEER, psrc=PEER_IP, pdst=OUR_IP)
    )
    + frame(
        Ether(src=PEER, dst=OURS) / IP(src=PEER_IP, dst=OUR_IP) / ICMP() / (b"x" * 56)
    ),
    "ping_waits_for_arp": frame(
        Ether(src=PEER, dst=OURS) / IP(src=PEER_IP, dst=OUR_IP) / ICMP()
    )
    + time(50)
    + frame(
        Ether(src=PEER, dst=OURS) / ARP(op=2, hwsrc=PEER, psrc=PEER_IP, pdst=OUR_IP)
    )
    + time(250),
    "ipv4_fragment": frame(
        Ether(src=PEER, dst=OURS) / IP(src=PEER_IP, dst=OUR_IP, flags="MF") / ICMP()
    ),
    "ipv4_options": frame(
        Ether(src=PEER, dst=OURS)
        / IP(src=PEER_IP, dst=OUR_IP, options=b"\x94\x04\x00\x00")
        / ICMP()
    ),
    "udp_echo": frame(
        Ether(src=PEER, dst="ff:ff:ff:ff:ff:ff")
        / ARP(op=1, hwsrc=PEER, psrc=PEER_IP, pdst=OUR_IP)
    )
    + frame(
        Ether(src=PEER, dst=OURS)
        / IP(src=PEER_IP, dst=OUR_IP)
        / UDP(sport=5000, dport=7)
        / b"echo"
    ),
    "udp_unreachable": frame(
        Ether(src=PEER, dst=OURS)
        / IP(src=PEER_IP, dst=OUR_IP)
        / UDP(sport=5000, dport=9)
        / b"nobody"
    ),
    "udp_broadcast": frame(
        Ether(src=PEER, dst="ff:ff:ff:ff:ff:ff")
        / IP(src=PEER_IP, dst="192.0.2.255")
        / UDP(sport=5000, dport=7)
        / b"all"
    ),
    "udp6_echo": frame(
        mcast("ff020000000000000000000000000001")
        / IPv6(src=PEER_LL, dst="ff02::1")
        / UDP(sport=5000, dport=7)
        / b"echo"
    )
    + frame(
        mcast("ff0200000000000000000001ff000001")
        / IPv6(src=PEER_LL, dst=solicited("00:1"), hlim=255)
        / ICMPv6ND_NS(tgt="fe80::1")
        / ICMPv6NDOptSrcLLAddr(lladdr=PEER)
    ),
    "router_advertisement": frame(
        mcast("ff020000000000000000000000000001")
        / IPv6(src=ROUTER_LL, dst="ff02::1", hlim=255)
        / ICMPv6ND_RA(routerlifetime=1800, chlim=64)
        / ICMPv6NDOptSrcLLAddr(lladdr=PEER)
        / ICMPv6NDOptMTU(mtu=1400)
        / ICMPv6NDOptPrefixInfo(
            prefix="2001:db8:1::",
            prefixlen=64,
            L=1,
            A=1,
            validlifetime=7200,
            preferredlifetime=3600,
        )
    )
    + time(100)
    + time(100),
    "duplicate_address_check": frame(
        mcast("ff0200000000000000000001ff000002")
        / IPv6(src="::", dst=solicited("00:2"), hlim=255)
        / ICMPv6ND_NS(tgt="fe80::2")
    ),
    "neighbor_advertisement": frame(
        mcast("ff020000000000000000000000000001")
        / IPv6(src=PEER_LL, dst="ff02::1", hlim=255)
        / ICMPv6ND_NA(tgt=PEER_LL, R=1, S=0, O=1)
    ),
    "neighbor_solicitation": frame(
        mcast("ff0200000000000000000001ff000001")
        / IPv6(src=PEER_LL, dst=solicited("00:1"), hlim=255)
        / ICMPv6ND_NS(tgt="fe80::1")
        / ICMPv6NDOptSrcLLAddr(lladdr=PEER)
    ),
    "mld_query": frame(
        mcast("ff020000000000000000000000000001")
        / IPv6(src=ROUTER_LL, dst="ff02::1", hlim=1)
        / IPv6ExtHdrHopByHop(options=[RouterAlert()])
        / ICMPv6MLQuery2()
    )
    + time(60),
    "echo_all_nodes": frame(
        mcast("ff020000000000000000000000000001")
        / IPv6(src=PEER_LL, dst="ff02::1")
        / ICMPv6EchoRequest()
    ),
    "extension_headers": frame(
        mcast("ff020000000000000000000000000001")
        / IPv6(src=PEER_LL, dst="ff02::1")
        / IPv6ExtHdrHopByHop()
        / IPv6ExtHdrDestOpt()
        / IPv6ExtHdrRouting(segleft=0)
        / ICMPv6EchoRequest()
    )
    + frame(
        mcast("ff020000000000000000000000000001")
        / IPv6(src=PEER_LL, dst="ff02::1")
        / IPv6ExtHdrFragment()
        / ICMPv6EchoRequest()
    ),
}


def main():
    out = Path(sys.argv[1])
    out.mkdir(parents=True, exist_ok=True)
    for name, ops in SEEDS.items():
        for cfg in (0, CFG_LL_READY, CFG_LL_READY | CFG_TX_CSUM):
            (out / f"{name}_{cfg}").write_bytes(bytes([cfg]) + ops)


if __name__ == "__main__":
    main()
