# SPDX-FileCopyrightText: 2026 Justin Mitchell
# SPDX-License-Identifier: Apache-2.0

"""Check the installed pack and built-in language reports on a paired emulator."""

import json
import os
from pathlib import Path

import pytest
from pebble_harness import notifications

PACK = os.getenv("FREEINK_RUSSIAN_PACK")
pytestmark = [
    pytest.mark.device_types("qemu"),
    pytest.mark.integration_boards("qemu_pebble/m33", "qemu_pebble/m4"),
    pytest.mark.skipif(
        not PACK, reason="Requires an empty emulator and a Russian pack"
    ),
]

SYSTEM_MESSAGE = 0x12
LIST_PACKS = 0x0D
LIST_RESPONSE = 0x0E
NO_ACTIVE_SLOT = 0xFF


def active_slot(phone, token):
    since = phone.inbox.mark()
    phone.send(SYSTEM_MESSAGE, bytes([0, LIST_PACKS, token]))
    response = phone.inbox.wait(
        SYSTEM_MESSAGE, lambda p: p[1:3] == bytes([LIST_RESPONSE, token]), 10, since
    )
    return response[3]


def test_installed_and_built_in(ui, phone):
    from libpebble2.protocol.system import WatchVersion, WatchVersionRequest
    from libpebble2.services.putbytes import PutBytes, PutBytesType

    catalog = Path(os.environ["FREEINK_MENU_CATALOG"]) / "menu_info.json"
    locales = [row[0] for row in json.loads(catalog.read_text())["entries"]]
    german = 5 + locales.index("de_DE")
    client = phone.pebble
    PutBytes(
        client, PutBytesType.File, Path(PACK).read_bytes(), bank=0, filename="lang-add"
    ).send()
    ui.wait_idle()

    # Installed slot zero and English have preference values 0 and 1.
    selections = [
        (0, "ru_RU", 0),
        (german, "de_DE", NO_ACTIVE_SLOT),
        (1, "en_US", NO_ACTIVE_SLOT),
        (0, "ru_RU", 0),
    ]
    for token, (value, locale, slot) in enumerate(selections, 1):
        notifications._blobdb(
            client, "insert", 0x0C, notifications._Key(b"language"), bytes([value])
        )
        ui.wait_idle()
        reply = client.send_and_read(
            WatchVersion(data=WatchVersionRequest()), WatchVersion, timeout=10
        )
        assert reply.data.language == locale
        assert active_slot(phone, token) == slot
