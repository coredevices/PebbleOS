# SPDX-License-Identifier: Apache-2.0

"""Updating the recovery partition from the normal firmware on virtual flash."""

import struct
import zlib
from pathlib import Path

import pytest
from harness.ble import REVERSED
from harness.device.qemu_adapter import SPI_FLASH_IMAGE
from pebble_harness.firmware import finish_firmware_install, stage_firmware
from pebble_harness.phone import IOS

pytestmark = [
    pytest.mark.device_types("qemu"),
    pytest.mark.integration_boards("qemu_pebble/m33"),
    pytest.mark.application("pebble/apps/normal"),
]


@pytest.mark.parametrize(
    "install", [False, True], ids=["restart-before-install", "install"]
)
def test_install_recovery(dut, build, phones, prf_bundle, install):
    from pbl.flash_layout import regions

    if not build.emulated or dut.type != "qemu":
        pytest.skip("only update recovery on QEMU's private flash")
    parts = regions(build)
    slot, slot_size = parts["FIRMWARE_SLOT_1"]
    safe, safe_size = parts["SAFE_FIRMWARE"]
    stage = slot + slot_size - safe_size
    flash = Path(dut.workdir, SPI_FLASH_IMAGE)
    before = flash.read_bytes()

    # QEMU adds the legacy FirmwareDescription on commit.
    payload = prf_bundle.firmware
    image = struct.pack("<III", 12, len(payload), zlib.crc32(payload)) + payload
    assert len(image) <= safe_size

    phone = phones(os=IOS, ppogatt=REVERSED).connect()
    assert not phone.watch_version().is_recovery
    cookies = stage_firmware(phone.pebble, prf_bundle)
    staged = flash.read_bytes()
    assert staged[slot:stage] == b"\xff" * (stage - slot)
    assert staged[stage : stage + len(image)] == image
    assert staged[safe : safe + safe_size] == before[safe : safe + safe_size]

    since = dut.logs.mark()
    if install:
        finish_firmware_install(phone.pebble, cookies)
        dut.wait_for_log("Rebooting to install firmware", 30, since)
        phone.disconnect()
        dut.wait_for_log("Updating PRF!", 30, since)
        dut.wait_for_log("Ready for communication", 30, since)
    else:
        phone.disconnect()
        dut.reset()
        assert not dut.logs.find("Updating PRF!", since)

    after = flash.read_bytes()
    if install:
        assert after[safe : safe + len(image)] == image
    else:
        assert after[safe : safe + safe_size] == before[safe : safe + safe_size]
    assert after[:slot] == before[:slot]
    assert after[slot + slot_size : safe] == before[slot + slot_size : safe]
