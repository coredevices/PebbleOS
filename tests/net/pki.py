# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Certificates for the TLS tests, and handing them to the stack."""

import datetime

from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, rsa
from cryptography.x509.oid import NameOID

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


def pem(obj):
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
        c.write_bytes(pem(cert))
        k.write_bytes(pem(key))
        return str(c), str(k)
