# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import re
import time

import pytest
from conftest import AP_IPV4, PASSPHRASE

WPA2 = {
    "wpa": "2",
    "wpa_key_mgmt": "WPA-PSK",
    "rsn_pairwise": "CCMP",
    "wpa_passphrase": PASSPHRASE,
}
WPA3 = {
    "wpa": "2",
    "wpa_key_mgmt": "SAE",
    "rsn_pairwise": "CCMP",
    "ieee80211w": "2",
    "sae_password": PASSPHRASE,
    "sae_pwe": "2",
}
MIXED = {
    **WPA2,
    "wpa_key_mgmt": "WPA-PSK SAE",
    "ieee80211w": "1",
    "sae_password": PASSPHRASE,
}
SCAN = re.compile(r"([0-9a-f:]{17}) +(\d+) MHz +(-?\d+) dBm (\S+) +(.*)$")


def status(dut, pattern, timeout=20):
    """Asks for the state of the station until a line of it matches."""
    deadline = time.monotonic() + timeout
    while True:
        try:
            return dut.run("net wifi status", pattern, timeout=1)
        except TimeoutError:
            if time.monotonic() > deadline:
                raise


def connect(dut, args, ip=True, timeout=20):
    """Joins a network, then takes an address from the access point and pings it."""
    dut.cmd("net wifi start")
    dut.cmd(f"net wifi connect {args}")
    m = status(dut, r"bssid ([0-9a-f:]{17}), (\d+) MHz, (\S+?)( mfp)?,", timeout)
    if ip:
        dut.cmd("net ipv4 dhcp")
        status_ip(dut)
        dut.run(f"net ping {AP_IPV4} 1", r"reply from")
    return m


def status_ip(dut, timeout=15):
    deadline = time.monotonic() + timeout
    while True:
        try:
            return dut.run("net ipv4", r"192\.0\.2\.\d+/24", timeout=1)
        except TimeoutError:
            if time.monotonic() > deadline:
                raise


def mac(dut):
    with open(f"/sys/class/net/{dut.iface}/address") as f:
        return f.read().strip()


def scan(dut, count, timeout=15):
    """The networks found, by name, once there are that many."""
    found = {}
    deadline = time.monotonic() + timeout
    while len(found) < count:
        dut.cmd("net wifi scan")
        try:
            while len(found) < count:
                m = dut.wait(SCAN, timeout=5)
                found[m.group(5)] = (m.group(1), int(m.group(2)), m.group(4))
        except TimeoutError:
            if time.monotonic() > deadline:
                raise
    return found


def test_scan(ap_factory, dut_factory):
    open_ap = ap_factory({"ssid": "open-net"})
    wpa2_ap = ap_factory({"ssid": "wpa2-net", "channel": "6", **WPA2}, ipv4=None)
    wpa3_ap = ap_factory({"ssid": "wpa3-net", "channel": "11", **WPA3}, ipv4=None)
    dut = dut_factory()
    dut.cmd("net wifi start")
    assert scan(dut, 3) == {
        "open-net": (open_ap.bssid, 2412, "open"),
        "wpa2-net": (wpa2_ap.bssid, 2437, "wpa2"),
        "wpa3-net": (wpa3_ap.bssid, 2462, "wpa3"),
    }


def test_open(ap_factory, dut_factory):
    ap = ap_factory({"ssid": "open-net"})
    dut = dut_factory()
    m = connect(dut, "open-net")
    assert (m.group(1), m.group(2), m.group(3)) == (ap.bssid, "2412", "open")


def test_wpa2(ap_factory, dut_factory):
    ap_factory({"ssid": "wpa2-net", **WPA2})
    dut = dut_factory()
    m = connect(dut, f"wpa2-net {PASSPHRASE}")
    assert m.group(3) == "wpa2"


def test_wpa3(ap_factory, dut_factory):
    ap_factory({"ssid": "wpa3-net", **WPA3})
    dut = dut_factory()
    m = connect(dut, f"wpa3-net {PASSPHRASE}")
    assert (m.group(3), m.group(4)) == ("wpa3", " mfp")


def test_transition_prefers_wpa3(ap_factory, dut_factory):
    ap_factory({"ssid": "mixed", **MIXED})
    dut = dut_factory()
    m = connect(dut, f"mixed {PASSPHRASE}")
    assert (m.group(3), m.group(4)) == ("wpa3", " mfp")


def test_transition_forced_wpa2(ap_factory, dut_factory):
    ap_factory({"ssid": "mixed", **MIXED})
    dut = dut_factory()
    m = connect(dut, f"-a wpa2 mixed {PASSPHRASE}")
    assert m.group(3) == "wpa2"


def test_owe(ap_factory, dut_factory):
    ap_factory(
        {
            "ssid": "owe-net",
            "wpa": "2",
            "wpa_key_mgmt": "OWE",
            "rsn_pairwise": "CCMP",
            "ieee80211w": "2",
        }
    )
    dut = dut_factory()
    m = connect(dut, "owe-net")
    assert (m.group(3), m.group(4)) == ("owe", " mfp")


def test_wrong_passphrase(ap_factory, dut_factory):
    ap_factory({"ssid": "wpa2-net", **WPA2})
    dut = dut_factory()
    dut.cmd("net wifi start")
    dut.cmd("net wifi connect wpa2-net notthepassphrase")
    status(dut, r"last failure passphrase", timeout=40)


def test_not_found(ap_factory, dut_factory):
    ap_factory({"ssid": "open-net"})
    dut = dut_factory()
    dut.cmd("net wifi start")
    dut.cmd("net wifi connect missing")
    status(dut, r"last failure not found", timeout=40)


def test_hidden(ap_factory, dut_factory):
    ap_factory({"ssid": "hidden-net", "ignore_broadcast_ssid": "1", **WPA2})
    dut = dut_factory()
    # Asked for by name in the second scan only
    connect(dut, f"-H hidden-net {PASSPHRASE}", timeout=40)


def test_bssid(ap_factory, dut_factory):
    ap_factory({"ssid": "same", "channel": "1"}, ipv4=None)
    ap = ap_factory({"ssid": "same", "channel": "11"})
    dut = dut_factory()
    m = connect(dut, f"-b {ap.bssid} same")
    assert (m.group(1), m.group(2)) == (ap.bssid, "2462")


def test_frequency(ap_factory, dut_factory):
    ap_factory({"ssid": "same", "channel": "1"}, ipv4=None)
    ap = ap_factory({"ssid": "same", "channel": "6"})
    dut = dut_factory()
    m = connect(dut, "-f 2437 same")
    assert (m.group(1), m.group(2)) == (ap.bssid, "2437")


def test_5ghz(ap_factory, dut_factory):
    ap = ap_factory(
        {
            "ssid": "five",
            "hw_mode": "a",
            "channel": "36",
            "country_code": "US",
            "ieee80211d": "1",
        }
    )
    dut = dut_factory()
    m = connect(dut, "-B 5 five")
    assert (m.group(1), m.group(2)) == (ap.bssid, "5180")


def test_reconnects_after_deauth(ap_factory, dut_factory):
    ap = ap_factory({"ssid": "wpa2-net", **WPA2})
    dut = dut_factory()
    connect(dut, f"wpa2-net {PASSPHRASE}", ip=False)
    ap.cli("deauthenticate", mac(dut))
    status(dut, r"state (connecting|idle)", timeout=10)
    status(dut, r"state connected", timeout=30)


def test_leaves_on_ap_loss(ap_factory, dut_factory):
    ap = ap_factory({"ssid": "open-net"})
    dut = dut_factory()
    connect(dut, "open-net", ip=False)
    ap.stop()
    status(dut, r"state (connecting|idle)", timeout=30)


def test_roams_on_transition_request(ap_factory, dut_factory):
    conf = {"ssid": "roam", **WPA2, "bss_transition": "1"}
    aps = [
        ap_factory({**conf, "channel": "1"}),
        ap_factory({**conf, "channel": "6"}, ipv4=None),
    ]
    dut = dut_factory()
    m = connect(dut, f"roam {PASSPHRASE}", ip=False)
    ap, other = aps if m.group(1) == aps[0].bssid else aps[::-1]
    channel = 1 if other is aps[0] else 6
    ap.cli(
        "bss_tm_req",
        mac(dut),
        "pref=1",
        "abridged=1",
        f"neighbor={other.bssid},0x0000,81,{channel},7,0301ff",
    )
    status(dut, rf"bssid {other.bssid}", timeout=30)


def test_signal_threshold(ap_factory, dut_factory):
    ap_factory({"ssid": "open-net"})
    dut = dut_factory()
    connect(dut, "open-net", ip=False)
    dut.cmd("net wifi signal -10")
    status(dut, r"signal low")
    dut.cmd("net wifi signal -95")
    dut.run("net wifi status", r"bssid")
    dut.run("net wifi status", r"bssid")
    assert "signal low" not in dut.log[-1]


def test_saved_networks(ap_factory, dut_factory):
    ap_factory({"ssid": "home", **WPA2})
    dut = dut_factory()
    dut.cmd("net wifi start")
    dut.cmd("net wifi save away somepassphrase")
    dut.cmd(f"net wifi save home {PASSPHRASE}")
    dut.run("net wifi saved", r"2: 'home', auto")
    dut.cmd("net wifi connect")
    status(dut, r"state connected, network 'home'", timeout=40)
    dut.cmd("net wifi forget away")
    dut.run("net wifi saved", r"1: 'home'")


def test_saved_network_that_cannot_be_joined(ap_factory, dut_factory):
    ap_factory({"ssid": "home", **WPA2})
    dut = dut_factory()
    dut.cmd("net wifi start")
    # A passphrase WPA2 does not take is not saved, a channel not allowed is passed over
    dut.run("net wifi save -a wpa2 bad short", r"\(-22\)")
    dut.cmd("net wifi save -f 2484 away somepassphrase")
    dut.cmd(f"net wifi save home {PASSPHRASE}")
    dut.run("net wifi saved", r"2: 'home'")
    dut.cmd("net wifi connect")
    status(dut, r"state connected, network 'home'", timeout=40)


def test_saved_networks_joined_on_start(ap_factory, dut_factory):
    ap_factory({"ssid": "home", **WPA2})
    dut = dut_factory()
    dut.cmd("net wifi start")
    dut.cmd(f"net wifi save home {PASSPHRASE}")
    dut.cmd("net wifi stop")
    dut.cmd("net wifi start")
    status(dut, r"state connected, network 'home'", timeout=40)


def test_mac_address(ap_factory, dut_factory):
    ap = ap_factory({"ssid": "open-net"})
    dut = dut_factory()
    dut.cmd("net wifi mac 02:12:34:56:78:9a")
    connect(dut, "open-net", ip=False)
    assert "02:12:34:56:78:9a" in ap.cli("all_sta")


@pytest.mark.parametrize("country", ["DE", "US"])
def test_country(ap_factory, dut_factory, country):
    dut = dut_factory()
    dut.cmd("net wifi start")
    dut.cmd(f"net wifi country {country}")
    dut.run("net wifi country", rf"^{country}")


def test_country_of_the_access_point(ap_factory, dut_factory):
    ap = ap_factory(
        {"ssid": "wpa2-net", **WPA2, "country_code": "US", "ieee80211d": "1"}
    )
    dut = dut_factory()
    connect(dut, f"wpa2-net {PASSPHRASE}", ip=False)
    dut.run("net wifi country", r"^US")
    # Kept while the station moves within the network or comes back to it
    ap.cli("deauthenticate", mac(dut))
    status(dut, r"state connecting", timeout=10)
    dut.run("net wifi country", r"^US")
    status(dut, r"state connected", timeout=30)
    dut.cmd("net wifi disconnect")
    dut.run("net wifi country", r"^00")
