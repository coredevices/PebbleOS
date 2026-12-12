# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import ipaddress
import socket
import subprocess
import time

import pytest
from conftest import DUT_IPV4, PREFIX, run

ECHO = 7
LEASED = "192.0.2.3"


@pytest.fixture
def dnsmasq(link, tmp_path):
    """DHCP for one address and DNS for test.example, on the link."""
    p = subprocess.Popen(
        [
            "dnsmasq",
            "--no-daemon",
            "--conf-file=/dev/null",
            f"--interface={link.ifname}",
            "--bind-dynamic",
            "--except-interface=lo",
            f"--dhcp-range={LEASED},{LEASED},255.255.255.0,2m",
            "--dhcp-option=option:router,192.0.2.1",
            "--dhcp-option=option:dns-server,192.0.2.1",
            f"--dhcp-leasefile={tmp_path / 'leases'}",
            "--no-resolv",
            "--no-hosts",
            "--address=/test.example/192.0.2.99",
            "--address=/test.example/2001:db8::99",
            "--log-facility=-",
        ],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(0.5)
    yield p
    p.terminate()
    p.wait()


def _command(addr, text, timeout=8):
    family = socket.AF_INET6 if len(addr) == 4 else socket.AF_INET
    s = socket.socket(family, socket.SOCK_DGRAM)
    s.settimeout(timeout)
    s.sendto(text.encode(), addr)
    return s


def _resolve(addr, name, family):
    s = _command(addr, f"resolve {name} {family}")
    data, _ = s.recvfrom(512)
    parts = data.decode().split()
    return int(parts[0]), [str(ipaddress.ip_address(a)) for a in parts[1:]]


def _dhcp(dut):
    _command((DUT_IPV4, ECHO), "dhcp")
    dut.expect(rf"net: ipv4 {LEASED}/24", timeout=20)


def test_dhcp_lease(dut, link, dnsmasq):
    _dhcp(dut)
    out = run("ping", "-c", "3", "-i", "0.2", "-W", "1", LEASED).stdout
    assert " 0% packet loss" in out


def test_resolve_from_dhcp_server(dut, link, dnsmasq):
    _dhcp(dut)
    addr = (LEASED, ECHO)
    assert _resolve(addr, "test.example", 4) == (1, ["192.0.2.99"])
    assert _resolve(addr, "WWW.Test.Example", 4) == (1, ["192.0.2.99"])
    assert _resolve(addr, "test.example", 6) == (1, ["2001:db8::99"])
    # Not served: dnsmasq answers with nothing found, having no upstream
    code, _ = _resolve(addr, "nowhere.invalid", 4)
    assert code in (-2, -11)
    assert _resolve(addr, "bad..name", 4)[0] == -22


def test_resolve_without_servers(dut, link):
    assert _resolve((DUT_IPV4, ECHO), "test.example", 4)[0] == -101


def test_resolve_from_advertised_server(dut, link, dnsmasq, tmp_path):
    run("ip", "addr", "add", f"{PREFIX}1/64", "dev", link.ifname)
    time.sleep(2)
    conf = tmp_path / "radvd.conf"
    conf.write_text(
        f"interface {link.ifname} {{\n"
        "  AdvSendAdvert on;\n  MinRtrAdvInterval 3;\n  MaxRtrAdvInterval 4;\n"
        f"  prefix {PREFIX}/64 {{ AdvOnLink on; AdvAutonomous on; }};\n"
        f"  RDNSS {PREFIX}1 {{ AdvRDNSSLifetime 60; }};\n}};\n"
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
        net = ipaddress.IPv6Network(f"{PREFIX}/64")
        dut.ipv6(lambda a: any(ipaddress.IPv6Address(x) in net for x in a), timeout=15)
        ll = next(a for a in dut.ipv6() if a.startswith("fe80:"))
        addr = (ll, ECHO, 0, socket.if_nametoindex(link.ifname))
        assert _resolve(addr, "test.example", 6) == (1, ["2001:db8::99"])
    finally:
        radvd.terminate()
        radvd.wait()
