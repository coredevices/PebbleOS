# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import re

import pytest
from harness.ble.classic import ClassicPhone
from harness.ble.virtual import HOST_ADDRESS
from harness.errors import Unsupported


class Sample:
    """The hands-free sample, driven through its shell and followed in what
    it prints."""

    def __init__(self, dut):
        self.dut = dut

    def run(self, command):
        return self.dut.prompt(command)

    def mark(self):
        return self.dut.logs.mark()

    def wait(self, pattern, timeout=10.0, since=0):
        """The match of the first line the sample printed with ``pattern``
        after mark ``since``."""
        pattern = rf"hfp_hf: {pattern}"
        record = self.dut.wait_for_log(pattern, timeout, since)
        return re.search(pattern, str(record))

    @property
    def address(self):
        """The address phones reach the device at."""
        return self.wait(r"address ((?:[0-9a-f]{2}:){5}[0-9a-f]{2})", 5).group(1)

    def forget(self):
        self.run("pairing forget")

    def link_status(self):
        return self.run("bt link status")


@pytest.fixture
def sample(dut):
    """The sample with no phone bonded or connected, left that way."""
    sample = Sample(dut)
    sample.forget()
    yield sample
    sample.forget()


@pytest.fixture
def phones(dut, test_results_dir):
    """Makes Classic phones on the harness's controller, one at a time:
    ``phones()`` powers one on, and the one before it off. They share their
    link keys, so the next is the same phone unless it is given another
    ``address``."""
    if not getattr(dut, "ble_controller", None):
        raise Unsupported("the setup has no controller for a phone")
    # A software controller has no address of its own, which Classic needs
    link = getattr(dut, "_virtual_link", None)
    if link is not None:
        link.set_host_address(HOST_ADDRESS)
    made = []
    keystore = os.path.join(test_results_dir, "classic-keys.json")
    # What a run before this one left
    if os.path.exists(keystore):
        os.remove(keystore)

    def make(**options):
        for phone in made:
            phone.close()
        phone = ClassicPhone(
            dut.ble_controller,
            keystore=keystore,
            snoop=os.path.join(test_results_dir, f"classic-{len(made)}.btsnoop"),
            **options,
        )
        made.append(phone)
        return phone.open()

    yield make
    for phone in made:
        phone.close()
    if link is not None:
        link.set_host_address(None)
