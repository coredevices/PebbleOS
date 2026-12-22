# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import time

import pytest
from conftest import PASSPHRASE, _sh
from test_station import WPA2, connect, mac, status

DUT_IPV4 = "192.0.2.1"
STA_IPV4 = "192.0.2.2"
SSID = "pbl-ap"


def start_ap(dut, args):
    dut.cmd("net wifi start")
    dut.cmd(f"net ipv4 set wlan0 {DUT_IPV4}/24")
    dut.cmd(f"net wifi ap start {args}")
    return status(
        dut, r"bssid ([0-9a-f:]{17}), (\d+) MHz, (\S+?)( mfp)?, (\d+) stations"
    )


def stations(dut, count, timeout=20):
    """The stations of the access point, once there are that many."""
    return status(dut, rf", {count} stations", timeout=timeout)


def join(sta, dut):
    """The station joins, takes an address and pings the access point."""
    sta.wait_log("CTRL-EVENT-CONNECTED")
    _sh("ip", "addr", "add", f"{STA_IPV4}/24", "dev", sta.iface)
    stations(dut, 1)
    deadline = time.monotonic() + 15
    while _sh("ping", "-c", "1", "-W", "1", DUT_IPV4, check=False).returncode != 0:
        assert time.monotonic() < deadline, "no reply from the access point"


def test_open(dut_factory, sta_factory):
    dut = dut_factory()
    m = start_ap(dut, SSID)
    assert m.group(1) == mac(dut)
    assert m.group(2) == "2412"
    assert m.group(3) == "open"
    sta = sta_factory({"ssid": f'"{SSID}"', "key_mgmt": "NONE", "scan_freq": "2412"})
    join(sta, dut)
    dut.run("net wifi status", rf"station {sta.addr}")


def test_wpa2(dut_factory, sta_factory):
    dut = dut_factory()
    m = start_ap(dut, f"-a wpa2 -f 2437 {SSID} {PASSPHRASE}")
    assert m.group(2) == "2437"
    assert m.group(3) == "wpa2"
    sta = sta_factory(
        {"ssid": f'"{SSID}"', "key_mgmt": "WPA-PSK", "psk": f'"{PASSPHRASE}"'}
    )
    join(sta, dut)


def test_wpa3(dut_factory, sta_factory):
    dut = dut_factory()
    m = start_ap(dut, f"-a wpa3 {SSID} {PASSPHRASE}")
    assert m.group(3) == "wpa3"
    assert m.group(4) == " mfp"
    sta = sta_factory(
        {
            "ssid": f'"{SSID}"',
            "key_mgmt": "SAE",
            "sae_password": f'"{PASSPHRASE}"',
            "ieee80211w": "2",
        }
    )
    join(sta, dut)


@pytest.mark.parametrize("key_mgmt", ["WPA-PSK", "SAE"])
def test_transition(dut_factory, sta_factory, key_mgmt):
    dut = dut_factory()
    m = start_ap(dut, f"{SSID} {PASSPHRASE}")
    assert m.group(3) == "wpa2/3"
    sta = sta_factory(
        {
            "ssid": f'"{SSID}"',
            "key_mgmt": key_mgmt,
            "psk": f'"{PASSPHRASE}"',
            "sae_password": f'"{PASSPHRASE}"',
            "ieee80211w": "1",
        }
    )
    join(sta, dut)
    assert f"key_mgmt={'SAE' if key_mgmt == 'SAE' else 'WPA2-PSK'}\n" in sta.cli(
        "status"
    )


def test_wrong_passphrase(dut_factory, sta_factory):
    dut = dut_factory()
    start_ap(dut, f"-a wpa2 {SSID} {PASSPHRASE}")
    sta = sta_factory(
        {"ssid": f'"{SSID}"', "key_mgmt": "WPA-PSK", "psk": '"wrongpassphrase"'}
    )
    sta.wait_log("CTRL-EVENT-SSID-TEMP-DISABLED")
    assert "CTRL-EVENT-CONNECTED" not in sta.log.read_text()
    stations(dut, 0)


def test_hidden(dut_factory, sta_factory):
    dut = dut_factory()
    start_ap(dut, f"-H -a wpa2 {SSID} {PASSPHRASE}")
    sta = sta_factory(
        {
            "ssid": f'"{SSID}"',
            "key_mgmt": "WPA-PSK",
            "psk": f'"{PASSPHRASE}"',
            "scan_ssid": "1",
        }
    )
    join(sta, dut)


def test_station_leaves(dut_factory, sta_factory):
    dut = dut_factory()
    start_ap(dut, f"-a wpa2 {SSID} {PASSPHRASE}")
    sta = sta_factory(
        {"ssid": f'"{SSID}"', "key_mgmt": "WPA-PSK", "psk": f'"{PASSPHRASE}"'}
    )
    join(sta, dut)
    sta.cli("disconnect")
    stations(dut, 0)


def test_stop_drops_stations(dut_factory, sta_factory):
    dut = dut_factory()
    start_ap(dut, f"-a wpa2 {SSID} {PASSPHRASE}")
    sta = sta_factory(
        {"ssid": f'"{SSID}"', "key_mgmt": "WPA-PSK", "psk": f'"{PASSPHRASE}"'}
    )
    join(sta, dut)
    dut.cmd("net wifi ap stop")
    sta.wait_log("CTRL-EVENT-DISCONNECTED")
    status(dut, r"state idle")


def test_dhcp_server(dut_factory, sta_factory, tmp_path):
    dut = dut_factory()
    start_ap(dut, SSID)
    dut.cmd("net ipv4 server start wlan0")
    sta = sta_factory({"ssid": f'"{SSID}"', "key_mgmt": "NONE"})
    sta.wait_log("CTRL-EVENT-CONNECTED")
    script = tmp_path / "udhcpc.sh"
    script.write_text(
        '#!/bin/sh\n[ "$1" = bound ] && echo "lease $ip $subnet $router $dns"\n'
    )
    script.chmod(0o755)
    out = _sh(
        "udhcpc", "-i", sta.iface, "-f", "-n", "-q", "-t", "5", "-s", str(script)
    ).stdout
    assert f"lease {STA_IPV4} 255.255.255.0 {DUT_IPV4} {DUT_IPV4}" in out
    dut.run("net ipv4 server leases", rf"{sta.addr} {STA_IPV4} 3\d\d\d s")


def test_station_after_access_point(dut_factory, ap_factory):
    dut = dut_factory()
    start_ap(dut, SSID)
    dut.cmd("net wifi ap stop")
    status(dut, r"state idle")
    dut.cmd("net ipv4 clear wlan0")
    ap_factory({"ssid": "net", **WPA2})
    connect(dut, f"net {PASSPHRASE}")
