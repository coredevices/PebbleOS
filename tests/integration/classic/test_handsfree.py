# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Hands-free calls of the sample, with a phone that has them."""

import pytest

pytestmark = [
    pytest.mark.application("samples/third_party/nimble/hfp_hf"),
    pytest.mark.integration_boards("qemu_pebble/m33"),
]


@pytest.fixture
def gateway(sample, phones):
    """The phone's side of hands-free, of a phone that paired and whose
    service the device connected."""
    sample.run("bt link discoverable on")
    since = sample.mark()
    phone = phones().connect(sample.address)
    assert phone.pair()
    gateway = phone.connect_handsfree()
    sample.wait(r"hands-free connected", 20, since)
    return gateway


def test_connects_the_service(sample, gateway):
    assert any("hands-free connected" in line for line in sample.run("bt hfp status"))


def test_encrypts_the_link_before_the_service(sample, phones):
    """A phone that goes for the service without pairing first."""
    sample.run("bt link discoverable on")
    since = sample.mark()
    phone = phones().connect(sample.address)

    phone.connect_handsfree()
    sample.wait(r"hands-free connected", 20, since)
    lines = [str(record) for record in sample.dut.logs.records[since:]]
    encrypted = next(
        i for i, line in enumerate(lines) if "classic encryption on" in line
    )
    connected = next(
        i for i, line in enumerate(lines) if "hands-free connected" in line
    )
    assert encrypted < connected
    assert phone.is_encrypted


def test_incoming_call_is_answered_from_the_device(sample, gateway):
    since = sample.mark()
    gateway.ring("600111222")
    sample.wait(r"ring", 10, since)
    sample.wait(r'call from "600111222"', 10, since)

    sample.run("bt hfp answer")
    gateway.wait_request("answer")
    gateway.call_active()
    sample.wait(r"call 1", 10, since)

    sample.run("bt hfp hangup")
    gateway.wait_request("hang_up")
    gateway.call_ended()
    sample.wait(r"call 0", 10, since)


def test_incoming_call_is_rejected_from_the_device(sample, gateway):
    since = sample.mark()
    gateway.ring("600111222")
    sample.wait(r"ring", 10, since)

    sample.run("bt hfp hangup")
    gateway.wait_request("hang_up")
    gateway.call_ended()
    sample.wait(r"callsetup 0", 10, since)


def test_dials_a_number(sample, gateway):
    sample.run("bt hfp dial 600333444")
    # As dialled: a voice call ends in a semicolon
    assert gateway.wait_request("dial") == "600333444;"
