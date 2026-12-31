# SPDX-FileCopyrightText: 2026 Justin Mitchell
# SPDX-License-Identifier: Apache-2.0

"""Opt-in language-switch exercise. No language pack is installed on the emulator."""

import json
import os
from pathlib import Path

import pytest
from pebble_harness import notifications
from pebble_harness.ui import Button

OUTPUT = os.getenv("FREEINK_MENU_PROOF")
pytestmark = [
    pytest.mark.device_types("qemu"),
    pytest.mark.boards("qemu_pebble/m33", "qemu_pebble/m4"),
    pytest.mark.skipif(not OUTPUT, reason="Explicit emulator language test only"),
]


def switch(dut, ui, index, locale):
    from libpebble2.protocol.system import WatchVersion, WatchVersionRequest

    notifications._blobdb(
        dut.protocol, "insert", 0x0C, notifications._Key(b"language"), bytes([index])
    )
    ui.wait_idle(timeout=12)
    info = dut.protocol.send_and_read(
        WatchVersion(data=WatchVersionRequest()), WatchVersion, timeout=10
    ).data
    assert info.language == locale, (locale, info.language)


def test_built_in_languages(dut, ui):
    out = Path(OUTPUT)
    out.mkdir(parents=True, exist_ok=True)
    ui.set_time(1767261600)
    catalog = Path(os.environ["FREEINK_MENU_CATALOG"])
    rows = json.loads((catalog / "menu_info.json").read_text())["entries"]
    names = {"zh_Hant": "zh_TW", "bg_BG": "bg"}
    for i, row in enumerate(rows, 5):
        locale = names.get(row[0], row[0])
        switch(dut, ui, i, locale)
        if locale in ("ru_RU", "ja_JP", "zh_TW", "uk_UA", "de_DE"):
            ui.press(Button.SELECT)
            ui.wait_idle()
            ui.press(Button.SELECT)
            image = ui.wait_idle()
            assert ui.top_window() == "Settings"
            image.save(out / (locale + ".png"))
            ui.go_home()
    switch(dut, ui, 1, "en_US")
