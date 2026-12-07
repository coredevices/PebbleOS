# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import datetime
import errno
import os
import socket
import ssl
import threading

import pytest
from conftest import DUT_IPV4
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, rsa
from cryptography.x509.oid import NameOID

ECHO = 7
TLS = 4433
NAME = "dut.test"
NOW = datetime.datetime.now(datetime.UTC)
DAY = datetime.timedelta(days=1)


def _key(kind):
    if kind == "rsa":
        return rsa.generate_private_key(public_exponent=65537, key_size=2048)
    return ec.generate_private_key(ec.SECP256R1())


def _cert(
    subject, key, issuer=None, issuer_key=None, ca=False, start=NOW - DAY, end=NOW + DAY
):
    b = (
        x509.CertificateBuilder()
        .subject_name(x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, subject)]))
        .issuer_name(
            x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, issuer or subject)])
        )
        .public_key(key.public_key())
        .serial_number(x509.random_serial_number())
        .not_valid_before(start)
        .not_valid_after(end)
        .add_extension(x509.BasicConstraints(ca=ca, path_length=None), critical=True)
    )
    if not ca:
        b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(subject)]), False)
    return b.sign(issuer_key or key, hashes.SHA256())


def _pem(obj):
    if isinstance(obj, x509.Certificate):
        return obj.public_bytes(serialization.Encoding.PEM)
    return obj.private_bytes(
        serialization.Encoding.PEM,
        serialization.PrivateFormat.PKCS8,
        serialization.NoEncryption(),
    )


class Pki:
    """A CA, and certificates for NAME it issues."""

    def __init__(self, kind):
        self.ca_key = _key(kind)
        self.ca = _cert("Test CA", self.ca_key, ca=True)
        self.kind = kind

    def issue(self, name=NAME, **kwargs):
        key = _key(self.kind)
        return _cert(name, key, "Test CA", self.ca_key, **kwargs), key

    def files(self, tmp_path, cert, key):
        c = tmp_path / "cert.pem"
        k = tmp_path / "key.pem"
        c.write_bytes(_pem(cert))
        k.write_bytes(_pem(key))
        return str(c), str(k)


@pytest.fixture
def clock(dut, chrony):
    """The wall clock of the stack, set from the host's over NTP."""
    u = _udp()
    u.sendto(b"sntp", (DUT_IPV4, ECHO))
    assert u.recvfrom(128)[0].split()[0] == b"0"


@pytest.fixture(scope="module", params=["ec", "rsa"])
def pki(request):
    return Pki(request.param)


def _udp():
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    s.settimeout(15)
    return s


def _creds(u, ca=None, cert=None, key=None):
    u.sendto(b"tlsclear", (DUT_IPV4, ECHO))
    for what, obj in (("ca", ca), ("cert", cert), ("key", key)):
        if obj is not None:
            pem = _pem(obj)
            for i in range(0, len(pem), 1024):
                u.sendto(
                    b"tlsput " + what.encode() + b" " + pem[i : i + 1024],
                    (DUT_IPV4, ECHO),
                )


def _server(ctx):
    """A TLS server on the host, for one connection: greeted, then echoed."""
    srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(("0.0.0.0", 0))
    srv.listen(1)
    srv.settimeout(15)
    out = {}

    def run():
        try:
            c, _ = srv.accept()
            with ctx.wrap_socket(c, server_side=True) as t:
                out["version"] = t.version()
                out["greeting"] = t.recv(100)
                t.sendall(b"echo me\n")
                out["echo"] = t.recv(100)
        except (OSError, ssl.SSLError) as e:
            out["error"] = e
        finally:
            srv.close()

    th = threading.Thread(target=run, daemon=True)
    th.start()
    return srv.getsockname()[1], th, out


def _server_ctx(pki, tmp_path, version, cert, key):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.minimum_version = ctx.maximum_version = version
    ctx.load_cert_chain(*pki.files(tmp_path, cert, key))
    return ctx


def _connect(u, port, name=NAME):
    u.sendto(f"tls {port} {name}".encode(), (DUT_IPV4, ECHO))
    data, _ = u.recvfrom(64)
    return int(data)


VERSIONS = [ssl.TLSVersion.TLSv1_2, ssl.TLSVersion.TLSv1_3]


@pytest.mark.parametrize("version", VERSIONS, ids=["1.2", "1.3"])
def test_client(dut, clock, pki, tmp_path, version):
    u = _udp()
    _creds(u, ca=pki.ca)
    port, th, out = _server(_server_ctx(pki, tmp_path, version, *pki.issue()))
    assert _connect(u, port) == 0
    th.join(5)
    assert "error" not in out
    assert out["version"] == {VERSIONS[0]: "TLSv1.2", VERSIONS[1]: "TLSv1.3"}[version]
    assert out["greeting"] == b"hello over tls\n"
    assert out["echo"] == b"echo me\n"


@pytest.mark.parametrize(
    "issue",
    [
        pytest.param(lambda pki: pki.issue(name="other.test"), id="other-name"),
        pytest.param(lambda pki: Pki(pki.kind).issue(), id="other-ca"),
        pytest.param(
            lambda pki: pki.issue(start=NOW - 3 * DAY, end=NOW - DAY), id="expired"
        ),
        pytest.param(
            lambda pki: pki.issue(start=NOW + DAY, end=NOW + 3 * DAY),
            id="not-yet-valid",
        ),
    ],
)
def test_client_refuses(dut, clock, pki, tmp_path, issue):
    u = _udp()
    _creds(u, ca=pki.ca)
    port, th, out = _server(
        _server_ctx(pki, tmp_path, ssl.TLSVersion.TLSv1_3, *issue(pki))
    )
    assert _connect(u, port) == -errno.EACCES
    th.join(5)
    assert "greeting" not in out


def test_client_needs_the_clock(dut, pki, tmp_path):
    u = _udp()
    _creds(u, ca=pki.ca)
    port, th, _ = _server(
        _server_ctx(pki, tmp_path, ssl.TLSVersion.TLSv1_3, *pki.issue())
    )
    assert _connect(u, port) == -errno.EACCES
    th.join(5)


def test_client_without_server(dut, pki):
    u = _udp()
    _creds(u, ca=pki.ca)
    assert _connect(u, 1) == -errno.ECONNREFUSED


def _client_ctx(pki, version):
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
    ctx.minimum_version = ctx.maximum_version = version
    ctx.load_verify_locations(cadata=_pem(pki.ca).decode())
    return ctx


def _dial(addr, pki, version=ssl.TLSVersion.TLSv1_3):
    s = socket.create_connection(addr, timeout=15)
    return _client_ctx(pki, version).wrap_socket(s, server_hostname=NAME)


@pytest.mark.parametrize("version", VERSIONS, ids=["1.2", "1.3"])
def test_server(dut, clock, pki, version):
    cert, key = pki.issue()
    _creds(_udp(), cert=cert, key=key)
    payload = bytes(i % 251 for i in range(64 * 1024))
    with _dial((DUT_IPV4, TLS), pki, version) as t:
        t.sendall(payload)
        got = b""
        while len(got) < len(payload):
            got += t.recv(65536)
        t.unwrap()
    assert got == payload
    dut.expect(r"net: tls accept 0")


@pytest.mark.parametrize("version", VERSIONS, ids=["1.2", "1.3"])
@pytest.mark.parametrize("half_record", [False, True], ids=["whole", "half"])
def test_server_truncated(dut, clock, pki, version, half_record):
    cert, key = pki.issue()
    _creds(_udp(), cert=cert, key=key)
    t = _dial((DUT_IPV4, TLS), pki, version)
    t.sendall(b"before the end")
    assert t.recv(100) == b"before the end"
    if half_record:
        # The header of an application data record, and less of it than it says
        with socket.socket(fileno=os.dup(t.fileno())) as raw:
            raw.sendall(b"\x17\x03\x03\x00\x40" + bytes(16))
    # Ended without close_notify
    t.shutdown(socket.SHUT_RDWR)
    t.close()
    dut.expect(rf"net: tls accept -{errno.ECONNRESET}")


def test_server_over_ipv6(dut, link, clock, pki):
    cert, key = pki.issue()
    _creds(_udp(), cert=cert, key=key)
    ll = next(a for a in dut.ipv6() if a.startswith("fe80:"))
    with _dial((f"{ll}%{link.ifname}", TLS), pki) as t:
        t.sendall(b"over ipv6")
        assert t.recv(100) == b"over ipv6"
        t.unwrap()
    dut.expect(r"net: tls accept 0")


def test_server_refused_by_client(dut, clock, pki):
    cert, key = Pki(pki.kind).issue()
    _creds(_udp(), cert=cert, key=key)
    with pytest.raises(ssl.SSLCertVerificationError):
        _dial((DUT_IPV4, TLS), pki)
    m = dut.expect(r"net: tls accept (-\d+)")
    assert int(m.group(1)) < 0
