# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The Classic link of the hands-free sample: pairing with a phone, and
getting back to it."""

import pytest

pytestmark = [
    pytest.mark.application("samples/third_party/nimble/hfp_hf"),
    pytest.mark.integration_boards("qemu_pebble/m33"),
]


def test_connectable(dut):
    dut.wait_for_log(r"hfp_hf: connectable over Classic", 10)


def test_pairs_while_discoverable(sample, phones):
    sample.run("bt link discoverable on")
    since = sample.mark()
    phone = phones().connect(sample.address)

    assert phone.pair()
    sample.wait(r"classic pairing done", 10, since)
    sample.wait(r"link key of type \d+ stored", 10, since)
    sample.wait(r"classic encryption on", 10, since)
    assert phone.is_encrypted
    assert any("encrypted" in line for line in sample.link_status())


def test_refuses_to_pair_when_not_discoverable(sample, phones):
    sample.run("bt link discoverable off")
    since = sample.mark()
    phone = phones().connect(sample.address)

    assert not phone.pair()
    assert not phone.is_encrypted
    assert not any("encrypted" in line for line in sample.link_status())
    assert sample.dut.logs.find(r"link key of type", since) is None
