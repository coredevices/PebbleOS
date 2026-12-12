# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""MQTT: the client against a broker on the host, publishing and subscribing at each quality of
service, with retained messages, sessions, wills, credentials, keep alive and TLS."""

import subprocess
import time

import pytest
from conftest import DUT_IPV4, ECHO, HOST_IPV4, SERVER, send_creds, udp
from pki import pem

PORT = 1883
AUTH_PORT = 1884
TLS_PORT = 8883
USER, PASSWORD = "device", "secret"
EACCES, EMSGSIZE = 13, 90


def _mosquitto(tmp_path, name, conf):
    path = tmp_path / f"{name}.conf"
    # As root, to read the files of the test
    path.write_text("\n".join(["user root"] + conf) + "\n")
    p = subprocess.Popen(
        ["mosquitto", "-c", str(path)],
        stdout=subprocess.DEVNULL,
        stderr=subprocess.DEVNULL,
    )
    time.sleep(0.5)
    return p


@pytest.fixture
def broker(link, tmp_path, request):
    """A broker on the host, on 1883, and over TLS on 8883 if the test has a pki."""
    conf = [f"listener {PORT} {HOST_IPV4}", "allow_anonymous true"]
    if "pki" in request.fixturenames:
        pki = request.getfixturevalue("pki")
        cert, key = pki.issue(name=SERVER)
        for name, obj in (("ca", pki.ca), ("cert", cert), ("key", key)):
            (tmp_path / f"{name}.pem").write_bytes(pem(obj))
        conf += [
            f"listener {TLS_PORT} {HOST_IPV4}",
            f"cafile {tmp_path / 'ca.pem'}",
            f"certfile {tmp_path / 'cert.pem'}",
            f"keyfile {tmp_path / 'key.pem'}",
        ]
    p = _mosquitto(tmp_path, "broker", conf)
    yield
    p.terminate()
    p.wait()


@pytest.fixture
def auth_broker(link, tmp_path):
    """A broker on the host that takes a user name and password, on 1884."""
    pw = tmp_path / "passwd"
    pw.touch(mode=0o600)
    subprocess.run(["mosquitto_passwd", "-b", str(pw), USER, PASSWORD], check=True)
    p = _mosquitto(
        tmp_path,
        "auth",
        [
            f"listener {AUTH_PORT} {HOST_IPV4}",
            "allow_anonymous false",
            f"password_file {pw}",
        ],
    )
    yield
    p.terminate()
    p.wait()


def _cmd(cmd, u=None):
    u = u or udp()
    u.sendto(cmd.encode(), (DUT_IPV4, ECHO))
    ret, session = u.recvfrom(64)[0].decode().split()
    return int(ret), int(session)


def _connect(
    id_="dev", ka=30, clean=1, port=PORT, extra="", mode="tcp", host=HOST_IPV4
):
    return _cmd(f"mqttconn {mode} {host} {port} {ka} {clean} {id_} {extra}".rstrip())


def _pub(topic, payload, qos=0, retain=False):
    cmd = ["mosquitto_pub", "-h", HOST_IPV4, "-t", topic, "-m", payload, "-q", str(qos)]
    subprocess.run(cmd + (["-r"] if retain else []), check=True)


class _Sub:
    """A subscriber on the host, collecting what it gets."""

    def __init__(self, topic, count=1, wait=10):
        self.p = subprocess.Popen(
            [
                "mosquitto_sub",
                "-h",
                HOST_IPV4,
                "-t",
                topic,
                "-v",
                "-q",
                "2",
                "-C",
                str(count),
                "-W",
                str(wait),
            ],
            stdout=subprocess.PIPE,
            stderr=subprocess.DEVNULL,
            text=True,
        )
        time.sleep(0.3)

    def lines(self):
        out, _ = self.p.communicate()
        return out.splitlines()


@pytest.mark.parametrize("qos", [0, 1, 2])
def test_publish_subscribe(dut, broker, qos):
    assert _connect() == (0, 0)
    assert _cmd(f"mqttsub {qos} dev/in/+") == (qos, 0)

    _pub("dev/in/a", f"to the device {qos}", qos)
    dut.expect(rf"net: mqtt dev/in/a {qos} 0 to the device {qos}")

    sub = _Sub("dev/out")
    assert _cmd(f"mqttpub {qos} 0 dev/out from the device")[0] == 0
    assert sub.lines() == ["dev/out from the device"]


def test_retained_and_unsubscribe(dut, broker):
    _pub("dev/state", "kept", 1, retain=True)
    assert _connect() == (0, 0)
    assert _cmd("mqttsub 1 dev/#") == (1, 0)
    dut.expect(r"net: mqtt dev/state 1 1 kept")

    assert _cmd("mqttunsub dev/#") == (0, 0)
    _pub("dev/after", "not for it", 1)
    _pub("dev/marker", "", 1)
    time.sleep(1)
    assert not [line for line in dut.log if "dev/after" in line]


def test_reply_from_callback(dut, broker):
    assert _connect() == (0, 0)
    assert _cmd("mqttsub 0 dev/in") == (0, 0)
    sub = _Sub("echo/reply")
    _pub("dev/in", "echo")
    assert sub.lines() == ["echo/reply echoed"]


def test_session(dut, broker):
    assert _connect(id_="kept", clean=0) == (0, 0)
    assert _cmd("mqttsub 1 dev/queued") == (1, 0)
    assert _cmd("mqttdisc") == (0, 0)

    # Queued by the broker while away, and given on reconnecting
    _pub("dev/queued", "while away", 1)
    assert _connect(id_="kept", clean=0) == (0, 1)
    dut.expect(r"net: mqtt dev/queued 1 0 while away")


def test_session_reply_from_callback(dut, broker):
    assert _connect(id_="kept", clean=0) == (0, 0)
    assert _cmd("mqttsub 1 dev/queued") == (1, 0)
    assert _cmd("mqttdisc") == (0, 0)

    # What comes along with the acknowledgement waits for the client to be there to reply with
    sub = _Sub("echo/reply")
    _pub("dev/queued", "echo", 1)
    assert _connect(id_="kept", clean=0) == (0, 1)
    assert sub.lines() == ["echo/reply echoed"]


def test_will(dut, broker):
    # Not published on disconnecting
    assert _connect(id_="w1") == (0, 0)
    sub = _Sub("will/w1", wait=3)
    assert _cmd("mqttdisc") == (0, 0)
    assert sub.lines() == []

    # Published once the device goes silent past the keep alive
    assert _connect(id_="w2", ka=1) == (0, 0)
    sub = _Sub("will/w2", wait=10)
    dut.proc.terminate()
    assert sub.lines() == ["will/w2 gone"]


def test_keep_alive(dut, broker):
    assert _connect(ka=1) == (0, 0)
    assert _cmd("mqttsub 0 dev/in") == (0, 0)
    # Kept up well past the 1.5 keep alive intervals the broker waits
    time.sleep(4)
    _pub("dev/in", "still there")
    dut.expect(r"net: mqtt dev/in 0 0 still there")
    assert not [line for line in dut.log if "mqtt process" in line]


def test_credentials(dut, auth_broker):
    assert _connect(port=AUTH_PORT, extra=f"{USER} wrong") == (-EACCES, 0)
    assert _connect(port=AUTH_PORT) == (-EACCES, 0)
    assert _connect(port=AUTH_PORT, extra=f"{USER} {PASSWORD}") == (0, 0)


def test_message_too_long(dut, broker):
    assert _connect() == (0, 0)
    assert _cmd("mqttsub 1 dev/in") == (1, 0)
    _pub("dev/in", "x" * 2000, 1)
    dut.expect(rf"net: mqtt process -{EMSGSIZE}")
    # Dropped, acknowledged, and the next one comes
    _pub("dev/in", "short", 1)
    dut.expect(r"net: mqtt dev/in 1 0 short")


def test_broker_goes_away(dut, broker):
    assert _connect() == (0, 0)
    subprocess.run(["pkill", "-x", "mosquitto"], check=True)
    dut.expect(r"net: mqtt process -\d+")
    assert _cmd("mqttsub 0 dev/in")[0] < 0


def test_tls(dut, names, pki, clock, broker):
    u = udp()
    send_creds(u, ca=pki.ca)
    assert _connect(mode="tls", port=TLS_PORT, host=SERVER) == (0, 0)
    assert _cmd("mqttsub 2 dev/in") == (2, 0)
    _pub("dev/in", "over tls", 2)
    dut.expect(r"net: mqtt dev/in 2 0 over tls")
