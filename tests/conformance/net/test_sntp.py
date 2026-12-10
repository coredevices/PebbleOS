# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import errno
import socket
import time

from conftest import DUT_IPV4

ECHO = 7


def _sntp(s, addr):
    s.sendto(b"sntp", addr)
    data, _ = s.recvfrom(128)
    ret, utc_ms, delay_ms = (int(x) for x in data.decode().split())
    return ret, utc_ms, delay_ms


def _check(ret, utc_ms, delay_ms):
    assert ret == 0
    assert abs(utc_ms / 1000 - time.time()) < 1
    assert delay_ms < 1000


def test_time_over_ipv4(dut, chrony):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(8)
    _check(*_sntp(s, (DUT_IPV4, ECHO)))


def test_time_over_ipv6(dut, link, chrony):
    ll = next(a for a in dut.ipv6() if a.startswith("fe80:"))
    s = socket.socket(socket.AF_INET6, socket.SOCK_DGRAM)
    s.settimeout(8)
    _check(*_sntp(s, (ll, ECHO, 0, socket.if_nametoindex(link.ifname))))


def test_no_server(dut):
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(8)
    ret, _, _ = _sntp(s, (DUT_IPV4, ECHO))
    # Port unreachable is not taken as an answer: the query times out
    assert ret == -errno.ETIMEDOUT
