/* SPDX-FileCopyrightText: 2026 Core Devices LLC */
/* SPDX-License-Identifier: Apache-2.0 */

#pragma once

// Test-only credentials, P-256: two CAs, and a certificate for example.com issued by the first,
// valid 2026 to 2036, with its key

static const char s_ca_pem[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBbjCCARSgAwIBAgIULZKNwPPL91GbkXiHy19tazlvwUkwCgYIKoZIzj0EAwIw\n"
    "FTETMBEGA1UEAwwKVGVzdCBjYSBDQTAeFw0yNjAxMDEwMDAwMDBaFw0zNjAxMDEw\n"
    "MDAwMDBaMBUxEzARBgNVBAMMClRlc3QgY2EgQ0EwWTATBgcqhkjOPQIBBggqhkjO\n"
    "PQMBBwNCAARWj1u+P5+eFTkT+l+mhg429eolzZ9QvU3Q0+6mKZ0B9H70blE9YQNx\n"
    "7k5lp2g6U8il1u6oJ1p7dGkXszJikfRZo0IwQDAdBgNVHQ4EFgQU37BxPIxPbmUF\n"
    "tvptiHvzUAxmC7MwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMCAgQwCgYI\n"
    "KoZIzj0EAwIDSAAwRQIgbKFHttjMvRmJyBVvxzPoEs8VchM+WjZyGReDBY7z3UoC\n"
    "IQDbJ9rzk2Ct87sTBHfby88DyQM9De8NpmQP5uxAuR6AYw==\n"
    "-----END CERTIFICATE-----\n";

static const char s_other_ca_pem[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBdDCCARqgAwIBAgIUE2vfZEvdu9co6SiDb/tGPVyNcF0wCgYIKoZIzj0EAwIw\n"
    "GDEWMBQGA1UEAwwNVGVzdCBvdGhlciBDQTAeFw0yNjAxMDEwMDAwMDBaFw0zNjAx\n"
    "MDEwMDAwMDBaMBgxFjAUBgNVBAMMDVRlc3Qgb3RoZXIgQ0EwWTATBgcqhkjOPQIB\n"
    "BggqhkjOPQMBBwNCAAQEhK8xx4L8HAvs8NuIj+WzoFkVwZAhXPiDF1TYl9jj5EMn\n"
    "5GGRPYZt6ARgbt/RyTDrC0hxxllMCV0zCo1PHb3To0IwQDAdBgNVHQ4EFgQU3BIO\n"
    "us/5GDGFfxMfQN6d+2AbdEIwDwYDVR0TAQH/BAUwAwEB/zAOBgNVHQ8BAf8EBAMC\n"
    "AgQwCgYIKoZIzj0EAwIDSAAwRQIgTKlM4z/DDAtek2TKFXx1SfMZt8KHI+fgRrxz\n"
    "BkWCJ6gCIQCg8mYLLBIofxBdvq4Qbe3T6FtA1Wod28uXyx4yJmKCSw==\n"
    "-----END CERTIFICATE-----\n";

static const char s_srv_cert_pem[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIBajCCARGgAwIBAgIBAjAKBggqhkjOPQQDAjAVMRMwEQYDVQQDDApUZXN0IGNh\n"
    "IENBMB4XDTI2MDEwMTAwMDAwMFoXDTM2MDEwMTAwMDAwMFowFjEUMBIGA1UEAwwL\n"
    "ZXhhbXBsZS5jb20wWTATBgcqhkjOPQIBBggqhkjOPQMBBwNCAAQQzsano7Jtv/3O\n"
    "CmZHJ2ATvhw7pGK9DMSlaMQpLWI+h6oD8O/PMH0sWmU2kg3rtUlVn0/knvy/v04E\n"
    "3s+uC+XPo1EwTzAWBgNVHREEDzANggtleGFtcGxlLmNvbTAJBgNVHRMEAjAAMAsG\n"
    "A1UdDwQEAwIHgDAdBgNVHSUEFjAUBggrBgEFBQcDAQYIKwYBBQUHAwIwCgYIKoZI\n"
    "zj0EAwIDRwAwRAIgAiiYSGJ2Vjj46rCRIhA4oEDeDNMPugVq9km0XgQRK5QCIFl2\n"
    "Xa6ZNMsp6oJaHYtOxVB6QYejHwqxE2fMroxcupcy\n"
    "-----END CERTIFICATE-----\n";

static const char s_srv_key_pem[] =
    "-----BEGIN EC PRIVATE KEY-----\n"
    "MHcCAQEEIIfgNquQutTUz1oMSeOzK3/QjGxWt1abqCEVC8NOIePKoAoGCCqGSM49\n"
    "AwEHoUQDQgAEEM7Gp6Oybb/9zgpmRydgE74cO6RivQzEpWjEKS1iPoeqA/DvzzB9\n"
    "LFplNpIN67VJVZ9P5J78v79OBN7Prgvlzw==\n"
    "-----END EC PRIVATE KEY-----\n";
