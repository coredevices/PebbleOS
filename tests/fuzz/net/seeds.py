# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Writes the seed inputs of the fuzzers. For fuzz_net_rx: frames of each protocol the stack takes,
as a host and a router on the link would send them, in the harness's input format."""

import struct
import sys
from pathlib import Path

from scapy.all import (
    ARP,
    BOOTP,
    DHCP,
    DNS,
    DNSQR,
    DNSRR,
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
    ICMPv6PacketTooBig,
    IPv6,
    IPv6ExtHdrDestOpt,
    IPv6ExtHdrFragment,
    IPv6ExtHdrHopByHop,
    IPv6ExtHdrRouting,
    RouterAlert,
)

OP_FRAME, OP_FIXED_FRAME, OP_TIME, OP_TCP_FRAME = 0, 1, 2, 3
CFG_TX_CSUM, CFG_LL_READY, CFG_DHCP = 0x01, 0x02, 0x04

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


def dhcp_reply(kind):
    return (
        Ether(src=PEER, dst="ff:ff:ff:ff:ff:ff")
        / IP(src="192.0.2.1", dst="255.255.255.255")
        / UDP(sport=67, dport=68)
        / BOOTP(op=2, yiaddr="192.0.2.50", chaddr=bytes.fromhex("020000000001"))
        / DHCP(
            options=[
                ("message-type", kind),
                ("server_id", "192.0.2.1"),
                ("subnet_mask", "255.255.255.0"),
                ("router", "192.0.2.1"),
                ("name_server", "192.0.2.1"),
                ("lease_time", 120),
                "end",
            ]
        )
    )


# Seeds of the receive path started with DHCP
DHCP_SEEDS = {
    "dhcp_lease": time(60)
    + follow(dhcp_reply("offer"))
    + follow(dhcp_reply("ack"))
    + time(255)
    + time(255),
    "dhcp_nak": time(60)
    + follow(dhcp_reply("offer"))
    + follow(dhcp_reply("nak"))
    + time(255),
}

# Responses to a query of www.example.com, the ID first, for the DNS parser
DNS_SEEDS = {
    "a": DNS(
        id=0x1001,
        qr=1,
        rd=1,
        ra=1,
        qd=DNSQR(qname="www.example.com", qtype="A"),
        an=DNSRR(rrname="www.example.com", type="A", ttl=300, rdata="192.0.2.1"),
    ),
    "aaaa": DNS(
        id=0x1003,
        qr=1,
        qd=DNSQR(qname="www.example.com", qtype="AAAA"),
        an=DNSRR(rrname="www.example.com", type="AAAA", ttl=300, rdata="2001:db8::1"),
    ),
    "cname": DNS(
        id=0x1001,
        qr=1,
        qd=DNSQR(qname="www.example.com", qtype="A"),
        an=DNSRR(
            rrname="www.example.com", type="CNAME", ttl=60, rdata="alias.example.com"
        )
        / DNSRR(rrname="alias.example.com", type="A", ttl=60, rdata="192.0.2.2"),
    ),
    "nxdomain": DNS(
        id=0x1001, qr=1, rcode=3, qd=DNSQR(qname="www.example.com", qtype="A")
    ),
}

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
    # Errors of a router for segments and datagrams of ours, too large for the path
    "frag_needed": ARP_REQ
    + frame(tcp4("S", seq=1000))
    + follow(tcp4("PA", b"hello"))
    + frame(
        Ether(src=PEER, dst=OURS)
        / IP(src="192.0.2.1", dst=OUR_IP)
        / ICMP(type=3, code=4, nexthopmtu=1000)
        / IP(src=OUR_IP, dst=PEER_IP)
        / TCP(sport=80, dport=40000, seq=0)
    )
    + frame(
        Ether(src=PEER, dst=OURS)
        / IP(src="192.0.2.1", dst=OUR_IP)
        / ICMP(type=3, code=4, nexthopmtu=600)
        / IP(src=OUR_IP, dst=PEER_IP)
        / UDP(sport=7, dport=40000)
    ),
    "packet_too_big": frame(
        Ether(src=PEER, dst=OURS)
        / IPv6(src=ROUTER_LL, dst="fe80::1")
        / ICMPv6PacketTooBig(mtu=1280)
        / IPv6(src="fe80::1", dst=PEER_LL)
        / TCP(sport=80, dport=40000, seq=0)
    )
    + frame(
        Ether(src=PEER, dst=OURS)
        / IPv6(src=ROUTER_LL, dst="fe80::1")
        / ICMPv6PacketTooBig(mtu=1300)
        / IPv6(src="fe80::1", dst=PEER_LL)
        / UDP(sport=7, dport=40000)
    ),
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
    "igmp_query": frame(
        Ether(src=PEER, dst="01:00:5e:00:00:01")
        / IP(src=PEER_IP, dst="224.0.0.1", ttl=1, proto=2, options=b"\x94\x04\x00\x00")
        / b"\x11\x64\x00\x00\x00\x00\x00\x00\x02\x7d\x00\x00"
    )
    + time(60),
    "igmp_v2_query": frame(
        Ether(src=PEER, dst="01:00:5e:00:00:01")
        / IP(src=PEER_IP, dst="224.0.0.1", ttl=1, proto=2, options=b"\x94\x04\x00\x00")
        / b"\x11\x64\x00\x00\x00\x00\x00\x00"
    )
    + time(60),
    "udp_group": ARP_REQ
    + frame(
        Ether(src=PEER, dst="01:00:5e:00:00:fb")
        / IP(src=PEER_IP, dst="224.0.0.251", ttl=1)
        / UDP(sport=5353, dport=7)
        / b"group"
    ),
    "udp6_group": frame(
        mcast("ff0200000000000000000000000000fb")
        / IPv6(src=PEER_LL, dst="ff02::fb", hlim=1)
        / UDP(sport=5353, dport=7)
        / b"group"
    ),
    "mdns_query": frame(
        Ether(src=PEER, dst="01:00:5e:00:00:fb")
        / IP(src=PEER_IP, dst="224.0.0.251", ttl=255)
        / UDP(sport=5353, dport=5353)
        / DNS(id=0, qd=DNSQR(qname="pebble.local", qtype="A"))
    ),
    "mdns_browse": frame(
        mcast("ff0200000000000000000000000000fb")
        / IPv6(src=PEER_LL, dst="ff02::fb", hlim=255)
        / UDP(sport=5353, dport=5353)
        / DNS(
            id=0,
            qd=DNSQR(qname="_http._tcp.local", qtype="PTR", unicastresponse=1),
            an=DNSRR(
                rrname="_http._tcp.local",
                type="PTR",
                ttl=4500,
                rdata="My Device._http._tcp.local",
            ),
        )
    ),
    "mdns_legacy": frame(
        Ether(src=PEER, dst="01:00:5e:00:00:fb")
        / IP(src=PEER_IP, dst="224.0.0.251")
        / UDP(sport=40000, dport=5353)
        / DNS(id=7, qd=DNSQR(qname="pebble.local", qtype="ALL"))
    ),
    "mdns_probe": frame(
        Ether(src=PEER, dst="01:00:5e:00:00:fb")
        / IP(src=PEER_IP, dst="224.0.0.251", ttl=255)
        / UDP(sport=5353, dport=5353)
        / DNS(
            id=0,
            qd=DNSQR(qname="pebble.local", qtype="ALL"),
            ns=DNSRR(rrname="pebble.local", type="A", rdata=PEER_IP),
        )
    ),
    "mdns_conflict": frame(
        Ether(src=PEER, dst="01:00:5e:00:00:fb")
        / IP(src=PEER_IP, dst="224.0.0.251", ttl=255)
        / UDP(sport=5353, dport=5353)
        / DNS(
            id=0,
            qr=1,
            aa=1,
            an=DNSRR(rrname="pebble.local", type="A", rclass=0x8001, rdata=PEER_IP),
        )
    )
    + time(20),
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


# fuzz_http: a byte for the side and the size of each read, then a response or a request
HTTP_CLIENT, HTTP_HEAD, HTTP_SERVER = 0x00, 0x02, 0x01
HTTP_SEEDS = {
    "response_length": (
        HTTP_CLIENT,
        b"HTTP/1.1 200 OK\r\nContent-Length: 5\r\nX: y \r\n\r\nhello",
    ),
    "response_chunked": (
        HTTP_CLIENT,
        b"HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked\r\n\r\n5;x=y\r\nhello\r\n0\r\nT: 1\r\n\r\n",
    ),
    "response_close": (HTTP_CLIENT, b"HTTP/1.0 200 OK\r\n\r\nuntil the end"),
    "response_continue": (
        HTTP_CLIENT,
        b"HTTP/1.1 100 Continue\r\n\r\nHTTP/1.1 204 No Content\r\n\r\n",
    ),
    "response_head": (HTTP_HEAD, b"HTTP/1.1 200 OK\r\nContent-Length: 100\r\n\r\n"),
    "request_get": (HTTP_SERVER, b"GET /a/b?c=d HTTP/1.1\r\nHost: x\r\n\r\n"),
    "request_post": (
        HTTP_SERVER,
        (
            b"POST /echo HTTP/1.1\r\nHost: x\r\nContent-Type: text/plain\r\nContent-Length: 5\r\n"
            b"Expect: 100-continue\r\n\r\nhello"
        ),
    ),
    "request_chunked": (
        HTTP_SERVER,
        b"POST / HTTP/1.1\r\nHost: x\r\nTransfer-Encoding: chunked\r\n\r\n0\r\n\r\n",
    ),
    "request_head": (HTTP_SERVER, b"HEAD / HTTP/1.0\r\n\r\n"),
}


# fuzz_mqtt: a byte for the size of each read and what the client does, then what the broker sends
MQTT_QOS2, MQTT_REPLY = 0x01, 0x02
CONNACK = b"\x20\x02\x00\x00"
SUBACK = b"\x90\x03\x00\x01\x02"
PUBACK = b"\x40\x02\x00\x02"
MQTT_SEEDS = {
    "connack": (0, CONNACK),
    "refused": (0, b"\x20\x02\x00\x05"),
    "publish_qos1": (
        MQTT_REPLY,
        CONNACK + SUBACK + PUBACK + b"\x32\x0a\x00\x03s/1\x00\x07temp" + b"\xd0\x00",
    ),
    "publish_qos2": (
        MQTT_QOS2,
        CONNACK
        + SUBACK
        + b"\x50\x02\x00\x02\x70\x02\x00\x02"
        + b"\x34\x07\x00\x01t\x00\x09ab\x34\x07\x00\x01t\x00\x09ab\x62\x02\x00\x09",
    ),
    "publish_retained": (0, CONNACK + b"\x91\x03\x00\x01\x80" + b"\x31\x04\x00\x01tz"),
    "publish_long": (
        0,
        CONNACK + SUBACK + PUBACK + b"\x32\xae\x02\x00\x01t\x00\x05" + bytes(300),
    ),
}


# fuzz_ppp: a configuration byte, then what the peer sends and the passing of time
PPP_BYTES, PPP_FRAME, PPP_TIME, PPP_REPLY = 0, 1, 2, 3
PPP_CREDENTIALS, PPP_SLOW_PORT = 0x01, 0x04
PPP_LCP, PPP_IPCP, PPP_IPV6CP, PPP_PAP = 0, 1, 2, 3
PPP_REQ, PPP_ACK, PPP_NAK, PPP_REJ, PPP_TERM = 1, 2, 3, 4, 5
PPP_OWN = 0x80


def ppp_frame(proto, info):
    return bytes([PPP_FRAME, 2 + len(info)]) + struct.pack(">H", proto) + info


def ppp_cp(proto, code, ident, data=b""):
    return ppp_frame(proto, struct.pack(">BBH", code, ident, 4 + len(data)) + data)


def ppp_reply(which, code, data=b""):
    return bytes([PPP_REPLY, which, code, len(data)]) + data


PPP_MAGIC = bytes([5, 6, 1, 2, 3, 4])
PPP_LCP_UP = ppp_cp(
    0xC021, PPP_REQ, 1, bytes([2, 6, 0, 0, 0, 0]) + PPP_MAGIC
) + ppp_reply(PPP_LCP, PPP_ACK | PPP_OWN)
PPP_IPCP_UP = (
    ppp_reply(PPP_IPCP, PPP_NAK, bytes([3, 6, 10, 64, 64, 2, 129, 6, 9, 9, 9, 9]))
    + ppp_reply(PPP_IPCP, PPP_ACK | PPP_OWN)
    + ppp_cp(0x8021, PPP_REQ, 1, bytes([3, 6, 10, 64, 64, 1]))
)
PPP_IPV6CP_UP = ppp_cp(
    0x8057, PPP_REQ, 1, bytes([1, 10, 0, 0, 0, 0, 0, 0, 0, 1])
) + ppp_reply(PPP_IPV6CP, PPP_ACK | PPP_OWN)
PPP_UP = PPP_LCP_UP + PPP_IPCP_UP + PPP_IPV6CP_UP
PPP_PING = bytes(IP(src="10.64.64.1", dst="10.64.64.2") / ICMP() / b"ping")
PPP_PING6 = bytes(IPv6(src="fe80::1", dst="ff02::1") / ICMPv6EchoRequest() / b"ping")
PPP_SEEDS = {
    "up": PPP_UP,
    "lcp_options": ppp_cp(
        0xC021,
        PPP_REQ,
        1,
        bytes([1, 4, 5, 0xDC, 2, 6, 0, 0, 0, 0, 3, 4, 0xC0, 0x23, 7, 2, 8, 2, 13, 3, 6])
        + PPP_MAGIC,
    )
    + ppp_reply(PPP_LCP, PPP_REJ | PPP_OWN)
    + ppp_reply(PPP_LCP, PPP_NAK, bytes([1, 4, 5, 0])),
    "pap": ppp_cp(0xC021, PPP_REQ, 1, bytes([3, 4, 0xC0, 0x23]) + PPP_MAGIC)
    + ppp_reply(PPP_LCP, PPP_ACK | PPP_OWN)
    + ppp_reply(PPP_PAP, 2, b"\x02ok")
    + PPP_IPCP_UP,
    "chap": ppp_cp(0xC021, PPP_REQ, 1, bytes([3, 5, 0xC2, 0x23, 5]) + PPP_MAGIC)
    + ppp_reply(PPP_LCP, PPP_ACK | PPP_OWN)
    + ppp_cp(0xC223, 1, 7, bytes([16]) + bytes(range(16)) + b"peer")
    + ppp_cp(0xC223, 3, 7, b"ok")
    + PPP_IPCP_UP
    + ppp_cp(0xC223, 1, 8, bytes([8]) + bytes(8))
    + ppp_cp(0xC223, 4, 8, b"no"),
    "pap_refused": ppp_cp(0xC021, PPP_REQ, 1, bytes([3, 4, 0xC0, 0x23]))
    + ppp_reply(PPP_LCP, PPP_ACK | PPP_OWN)
    + ppp_reply(PPP_PAP, 3, b"\x02no")
    + bytes([PPP_TIME, 60]),
    "packets": PPP_UP
    + bytes([PPP_TIME, 15])
    + ppp_frame(0x0021, PPP_PING)
    + ppp_frame(0x0057, PPP_PING6),
    "echo": PPP_UP
    + ppp_cp(0xC021, 9, 7, bytes(4))
    + bytes([PPP_TIME, 100])
    + ppp_cp(0xC021, 10, 1, bytes(4))
    + bytes([PPP_TIME, 100]) * 4,
    "terminate": PPP_UP + ppp_cp(0xC021, PPP_TERM, 3) + bytes([PPP_TIME, 60]),
    "renegotiate": PPP_UP + PPP_LCP_UP,
    "rejects": PPP_UP
    + ppp_frame(0x80FD, bytes([1, 1, 0, 4]))
    + ppp_cp(0x8021, 33, 1)
    + ppp_cp(0xC021, 8, 1, struct.pack(">H", 0x8057))
    + ppp_cp(0xC021, 7, 1, bytes([1, 1, 0, 4])),
    "raw": bytes(
        [
            PPP_BYTES,
            12,
            0x7E,
            0xFF,
            0x7D,
            0x23,
            0xC0,
            0x21,
            0x7D,
            0x7E,
            0x7E,
            0x21,
            0x45,
        ]
    )
    + bytes([0x7E]),
    "timeouts": bytes([PPP_TIME, 30]) * 12,
}


def main():
    out = Path(sys.argv[-1])
    out.mkdir(parents=True, exist_ok=True)
    if "--ppp" in sys.argv:
        for name, ops in PPP_SEEDS.items():
            for cfg in (
                0,
                PPP_CREDENTIALS,
                PPP_CREDENTIALS | PPP_SLOW_PORT,
            ):
                (out / f"{name}_{cfg}").write_bytes(bytes([cfg]) + ops)
        return
    if "--dns" in sys.argv:
        for name, msg in DNS_SEEDS.items():
            (out / name).write_bytes(bytes(msg))
        return
    if "--mqtt" in sys.argv:
        for name, (ops, msg) in MQTT_SEEDS.items():
            for read in (0, 3 << 2, 255 & ~3):
                (out / f"{name}_{read}").write_bytes(bytes([ops | read]) + msg)
        return
    if "--http" in sys.argv:
        for name, (side, msg) in HTTP_SEEDS.items():
            for read in (0, 7 << 2, 255 & ~3):
                (out / f"{name}_{read}").write_bytes(bytes([side | read]) + msg)
        return
    for name, ops in SEEDS.items():
        for cfg in (0, CFG_LL_READY, CFG_LL_READY | CFG_TX_CSUM):
            (out / f"{name}_{cfg}").write_bytes(bytes([cfg]) + ops)
    for name, ops in DHCP_SEEDS.items():
        (out / name).write_bytes(bytes([CFG_DHCP | CFG_LL_READY]) + ops)


if __name__ == "__main__":
    main()
