# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import re
import time

from conftest import DUT_IPV4, HOST_IPV4, run
from scapy.all import ICMP, IP, Ether, srp


def test_ping(dut):
    out = run("ping", "-c", "5", "-i", "0.2", "-W", "1", DUT_IPV4).stdout
    assert " 0% packet loss" in out


def test_ping_flood_rate_limited(dut):
    out = run("ping", "-f", "-c", "2000", "-W", "1", DUT_IPV4, check=False).stdout
    m = re.search(r"(\d+) received.*time (\d+)ms", out)
    received, ms = int(m.group(1)), int(m.group(2))
    # Echo replies are limited to 100 a second, after a burst of 20
    assert 0 < received <= 20 + 100 * (ms + 1000) // 1000

    time.sleep(0.5)
    out = run("ping", "-c", "3", "-i", "0.2", "-W", "1", DUT_IPV4).stdout
    assert " 0% packet loss" in out


def test_broadcast_echo_ignored(dut, link):
    req = Ether(dst="ff:ff:ff:ff:ff:ff") / IP(src=HOST_IPV4, dst="192.0.2.255") / ICMP()
    ans, _ = srp(req, iface=link.ifname, timeout=1)
    assert not ans


def test_fragment_dropped(dut, link):
    run("ping", "-c", "1", "-W", "1", DUT_IPV4)
    req = (
        Ether(dst=_dut_mac(link)) / IP(src=HOST_IPV4, dst=DUT_IPV4, flags="MF") / ICMP()
    )
    ans, _ = srp(req, iface=link.ifname, timeout=1)
    assert not ans


def test_options(dut, link):
    run("ping", "-c", "1", "-W", "1", DUT_IPV4)
    mac = _dut_mac(link)

    def ping(options):
        req = Ether(dst=mac) / IP(src=HOST_IPV4, dst=DUT_IPV4, options=options) / ICMP()
        ans, _ = srp(req, iface=link.ifname, timeout=1)
        return bool(ans)

    # Skipped, but source routes, which would have replies go the way they name
    assert ping(b"\x01\x01\x01\x01")
    assert ping(b"\x94\x04\x00\x00")
    assert not ping(b"\x83\x07\x04" + bytes(4) + b"\x00")


def _dut_mac(link):
    out = run("ip", "neigh", "show", DUT_IPV4, "dev", link.ifname).stdout
    return out.split("lladdr ")[1].split()[0]
