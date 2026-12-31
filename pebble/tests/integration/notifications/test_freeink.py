# SPDX-FileCopyrightText: 2026 Justin Mitchell
# SPDX-License-Identifier: Apache-2.0

"""Check one-bit text and resource compatibility through the notification service."""

import os
from pathlib import Path
from unicodedata import normalize

import pytest
from pebble_harness import notifications
from pebble_harness.ui import Button
from PIL import Image

CLOCK = 1767261600
SETTINGS = 0x0C
OUTPUT = os.getenv("FREEINK_OUTPUT")
BASELINE = os.getenv("FREEINK_BASELINE")
MODE = os.getenv("FREEINK_CASES", "settings")
pytestmark = [
    pytest.mark.device_types("qemu"),
    pytest.mark.boards("qemu_pebble/m33", "qemu_pebble/m4"),
    pytest.mark.skipif(not OUTPUT, reason="Opt in with FREEINK_OUTPUT"),
]


def _examples(default):
    if MODE == "parity":
        return [
            ("latin", default - 1, "Café déjà vu!\n08:25 – 13:40\nMilk & honey"),
            ("mixed", default, "See you\nat 5:25 ☕\nSee ya! 🙂"),
            ("emoji", default + 1, "😀 👍 🎉\n♥ ☕ ⭐"),
        ]
    if MODE == "settings":
        return [
            (name, size, "Привет!\nЯ у метро.")
            for name, size in (
                ("smaller", default - 1),
                ("default", default),
                ("larger", default + 1),
                ("system", 4),
            )
        ]
    if MODE == "languages":
        samples = [
            ("moscow", default, "Чек № 525\nСпасибо! ☆"),
            ("kyiv", default, "Привіт!\nЯк справи?"),
            ("hebrew", default, "שלום עולם!\nמה נשמע?"),
        ]
        if os.getenv("FREEINK_KANA"):
            samples.append(("kana", default, "おはよう。\nこんにちは"))
        if os.getenv("FREEINK_EAST"):
            samples.extend(
                [
                    ("cn", default, "简体中文\n通知设置"),
                    ("ja", default, "日本語\nメッセージ"),
                ]
            )
        if os.getenv("FREEINK_ARABIC"):
            samples.append(("arabic", default, "مرحبا بك\nكيف حالك؟"))
        return samples
    if MODE == "accents":
        lines = [
            ("russian", 2, "Ёж и Йога"),
            ("ukrainian", 1, "Їжак і їжа"),
            ("latin", 2, "Café Málaga"),
        ]
        if os.getenv("FREEINK_KANA"):
            lines.append(("kana", 2, "ガラス ぽん"))
        return [
            sample
            for name, size, text in lines
            for sample in (
                (name, size, text),
                (name + "-nfd", size, normalize("NFD", text)),
            )
        ]
    pytest.fail(f"Unknown notification test {MODE}")


def test_notification_text(dut, ui):
    directory = Path(OUTPUT)
    directory.mkdir(parents=True, exist_ok=True)
    notifications.clear(dut)
    default = 2 if ui.wait_idle().height >= 200 else 1
    reference = None
    for name, size, body in _examples(default):
        notifications._blobdb(
            dut.protocol,
            "insert",
            SETTINGS,
            notifications._Key(b"notifTextSize"),
            bytes([size]),
        )
        # Keep the clock and relative timestamp stable during long emulator runs.
        ui.set_time(CLOCK)
        since = dut.logs.mark()
        notifications.send(
            dut,
            body,
            app="Анна" if MODE in ("settings", "accents") else "Epic Games",
            timestamp=CLOCK,
        )
        dut.wait_for_log(r"Notification added", timeout=10, since=since)
        image = ui.wait_idle(timeout=15)
        assert ui.modal_stack()
        image.save(directory / (name + ".png"))
        if BASELINE:
            with Image.open(Path(BASELINE) / (name + ".png")) as expected:
                assert image.size == expected.size
                assert (
                    image.convert("RGB").tobytes() == expected.convert("RGB").tobytes()
                ), name
        if name == "system" or name.endswith("-nfd"):
            assert image.tobytes() == reference, name
        elif name == "default" or MODE == "accents":
            reference = image.tobytes()
        ui.press(Button.BACK)
        ui.wait_idle()
        assert not ui.modal_stack()
        notifications.clear(dut)
