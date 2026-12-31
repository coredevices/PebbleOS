# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Exercise Chat over the watch's system session, including the notification UI."""

import struct
import time
import uuid

import pytest
from pebble_harness.blobdb import (
    Attribute,
    BlobDB,
    Database,
    ItemType,
    Layout,
    Status,
    attribute,
    timeline_item,
)
from pebble_harness.chat import (
    ACT,
    ARCHIVE,
    AVATAR,
    CHAT,
    DELETE,
    EDIT,
    FIND_CHAT,
    GET_FULL_TEXT,
    GET_MESSAGES,
    GIFS,
    IMAGING,
    MARK_READ,
    MARK_UNREAD,
    NEWEST,
    PHOTO,
    QUOTE,
    REACT,
    REPLY_TO,
    SEARCH,
    SEND,
    SEND_GIF,
    WORDS,
    FakeChat,
    chat_row,
    message,
    message_row,
    network_row,
)
from pebble_harness.notifications import ANDROID_DATA_SOURCE
from pebble_harness.phone import Inbox, Phone
from pebble_harness.ui import Button
from pebble_harness.voice import VoicePhone

OPEN_ACTION, CHAT_ID = 0x15, 59
CHAT_APP_UUID = uuid.UUID("0863fc6a-66c5-4f62-ab8a-82ed00a98b5d")


@pytest.fixture
def peer(dut):
    phone = Phone()
    phone.pebble = dut.protocol
    phone.inbox = Inbox()
    handle = phone.pebble.register_raw_inbound_handler(phone.inbox)
    try:
        yield phone
    finally:
        phone.pebble.unregister_endpoint(handle)


@pytest.fixture
def chat(peer):
    fake = FakeChat(peer)
    try:
        yield fake
    finally:
        fake.close()


def choose_action(ui, index=0):
    ui.press(Button.SELECT)
    ui.wait_idle()
    if index:
        ui.press(Button.DOWN, presses=index)
    ui.press(Button.SELECT)


def test_open_and_send(chat, ui):
    draft = "é".encode() * 256
    chat.open(draft + b"!", status=1)
    chat.open(draft)
    chat.refresh()
    page = chat.request(GET_MESSAGES)
    assert struct.unpack_from("<q", page, 20)[0] == NEWEST
    chat.rows(page, [])
    ui.wait_idle()
    choose_action(ui)
    sent = chat.request(SEND)
    assert sent[20:] == b"\x00" + chat.chat_id + b"\x01" + attribute(
        Attribute.BODY, draft
    )
    # The cache update can arrive before Result.
    chat.put(Database.CHAT_MESSAGES, sent[4:20], message(chat.chat_id, 1000, draft, 1))
    chat.result(sent)
    ui.press(Button.BACK, presses=2)


@pytest.mark.parametrize("match", ["known", "lookup", "missing"])
def test_open_android_notification(dut, peer, chat, ui, match):
    notification = uuid.uuid4()
    db = BlobDB(peer)
    now = 1767261600
    ui.set_time(now)
    action = [(Attribute.TITLE, "Open chat")]
    if match == "known":
        action.append((CHAT_ID, chat.chat_id))
    elif match == "missing":
        chat.put(Database.CHATS, chat.chat_id, chat.row)
    item = timeline_item(
        notification,
        ItemType.NOTIFICATION,
        Layout.NOTIFICATION,
        now,
        [
            (Attribute.TITLE, "Ada"),
            (Attribute.SUBTITLE, "Group"),
            (Attribute.BODY, "Hello"),
        ],
        [(1, OPEN_ACTION, action)],
        parent_id=ANDROID_DATA_SOURCE,
    )
    since = dut.logs.mark()
    try:
        assert db.insert(Database.NOTIFICATIONS, notification, item) == Status.SUCCESS
        dut.wait_for_log(r"Notification added", timeout=10, since=since)
        ui.wait_idle()
        ui.press(Button.SELECT)
        ui.wait_idle()
        ui.press(Button.SELECT)
        chat.refresh()
        if match == "known":
            # The notification can arrive before the chat's row.
            chat.put(Database.CHATS, chat.chat_id, chat.row)
            assert not [p for p in peer.inbox.received(CHAT) if p[0] == FIND_CHAT]
        else:
            find = chat.request(FIND_CHAT)
            assert find[4:] == (
                struct.pack("<qB", now * 1000, 4)
                + attribute(32, "")
                + attribute(Attribute.TITLE, "Ada")
                + attribute(Attribute.SUBTITLE, "Group")
                + attribute(Attribute.BODY, "Hello")
            )
            if match == "lookup":
                chat.rows(find, [(chat.chat_id, chat.row)])
            else:
                # Not found leaves the user in the inbox.
                chat.result(find, 2)
                ui.wait_idle()
                ui.press(Button.SELECT)
        assert chat.request(GET_MESSAGES)[4:20] == chat.chat_id
        ui.press(Button.BACK, presses=2)
    finally:
        db.delete(Database.NOTIFICATIONS, notification)


def test_cached_photo_and_reconnect(build, peer, chat, ui):
    key = uuid.uuid4().bytes
    photos = bytes([2, 4, 80, 0, 20, 0, 4, 80, 0, 20, 0])
    row = (
        b"\x01" + chat.chat_id + struct.pack("<qBB", 1000, 0, 1) + attribute(58, photos)
    )
    # The message can precede its chat. An unknown network must work too.
    chat.put(Database.CHAT_MESSAGES, key, row)
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open()
    chat.refresh()
    if build.platform != "flint":
        # The second transfer waits for the first, even for a missing photo. Answer both before
        # taking screenshots: on a slow host those outlast the watch's 10 s wait for a photo.
        chat.image(PHOTO, key, missing=True)
        chat.image(PHOTO, key, index=1)
    shown = ui.wait_idle()
    photos = [p for p in peer.inbox.received(IMAGING) if p[2] == PHOTO]
    assert len(photos) == (0 if build.platform == "flint" else 2)
    since = peer.inbox.mark()
    try:
        # A legacy four-byte capability field removes bit 32.
        peer.send(
            0x11,
            b"\x01" + struct.pack(">III", 0, 0, 2) + bytes([2, 4, 0, 0]) + bytes(4),
        )
        ui.wait_idle()
        assert not peer.inbox.received(CHAT, since)
    finally:
        peer.pebble.announce()
    chat.refresh()
    if build.platform != "flint":
        # A reconnect asks for the photos again, so the one shown is gone until it arrives.
        assert ui.wait_idle().tobytes() != shown.tobytes()
    ui.press(Button.BACK, presses=2)


def test_fake_history_and_full_text(chat, ui):
    # Every message has the same timestamp and text. Only UUID breaks ties.
    def entry(i):
        return chat.chat_id[:15] + bytes([i]), message(chat.chat_id, 1000, "Again", 2)

    for i in range(33, 43):
        key, value = entry(i)
        chat.put(Database.CHAT_MESSAGES, key, value)
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open()
    chat.refresh()
    ui.wait_idle()
    ui.press(Button.UP)
    choose_action(ui, 1)
    full = chat.request(GET_FULL_TEXT)
    assert full[4:20] == entry(42)[0]
    chat.rows(
        full,
        [
            (
                entry(42)[0],
                message(chat.chat_id, 1000, "Beginning " + "Full text " * 120),
            )
        ],
    )
    first = ui.wait_idle()
    ui.press(Button.DOWN)
    assert ui.wait_idle().tobytes() != first.tobytes()
    ui.press(Button.BACK)
    # Answer before taking screenshots. On a slow link, waiting for a stable
    # frame can outlast the watch's request timeout.
    for cursor in (33, 25, 17, 9):
        ui.press(Button.UP, presses=12)
        page = chat.request(GET_MESSAGES)
        assert page[20:44] == struct.pack("<q", 1000) + entry(cursor)[0]
        # Send oldest first to exercise local sorting.
        chat.rows(page, [entry(i) for i in range(cursor - 8, cursor)], more=cursor > 9)
        ui.wait_idle()
    ui.press(Button.UP, presses=12)
    choose_action(ui, 1)
    late = chat.request(GET_FULL_TEXT)
    ui.wait_idle()
    assert late[4:20] == entry(1)[0]
    # Leave the message before its full text arrives. The stale reply must not
    # cover the new selection or intercept its buttons.
    ui.press(Button.DOWN)
    chat.rows(late, [(entry(1)[0], message(chat.chat_id, 1000, "Too late"))])
    # From message 2, reach 26 and press once more to request newer rows.
    ui.press(Button.DOWN, presses=25, settle=False)
    page = chat.request(GET_MESSAGES)
    assert page[20:44] == struct.pack("<q", 1000) + entry(35)[0]
    # A phone may fit fewer than the requested number of rows per packet.
    chat.rows(page, [entry(i) for i in (34, 33, 32)], more=True)
    page = chat.request(GET_MESSAGES)
    assert page[20:44] == struct.pack("<q", 1000) + entry(32)[0]
    chat.rows(page, [entry(i) for i in (31, 30, 29, 28, 27)], more=True)
    ui.wait_idle()
    ui.press(Button.DOWN, presses=8)
    ui.wait_idle()
    choose_action(ui, 1)
    assert chat.request(GET_FULL_TEXT)[4:20] == entry(34)[0]
    ui.wait_idle()
    ui.press(Button.BACK, presses=2)


@pytest.mark.platforms("flint")
def test_text_only_attachments(chat, peer, ui):
    chat.row = chat_row(avatar=1)
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    key = uuid.uuid4().bytes
    photos = bytes([5]) + struct.pack("<BHH", 4, 300, 300) * 5
    row = (
        b"\x01" + chat.chat_id + struct.pack("<qBB", 1000, 0, 2) + attribute(58, photos)
    )
    chat.put(Database.CHAT_MESSAGES, key, row + attribute(Attribute.BODY, "Caption"))
    chat.open()
    chat.refresh()
    before = ui.wait_idle()
    chat.put(
        Database.CHAT_MESSAGES, key, row + attribute(Attribute.BODY, "New caption")
    )
    assert ui.wait_idle().tobytes() != before.tobytes()
    ui.press(Button.BACK)
    ui.wait_idle()
    assert not [p for p in peer.inbox.received(IMAGING) if p[2] in (PHOTO, AVATAR)]
    ui.press(Button.BACK)


@pytest.mark.platforms("emery", "gabbro")
def test_fake_avatar_cache(chat, peer, ui):
    chat.row = chat_row(avatar=1)
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open()
    chat.refresh()
    chat.rows(chat.request(GET_MESSAGES), [])
    # Round headers have no avatar. Rectangular headers share the list's cache.
    width, height = ui.wait_idle().size
    if width == height:
        ui.press(Button.BACK)
    chat.image(AVATAR, chat.chat_id)
    ui.wait_idle()
    if width != height:
        ui.press(Button.BACK)
        ui.wait_idle()
    mark = peer.inbox.mark()
    ui.press(Button.SELECT)
    ui.wait_idle()
    ui.press(Button.BACK)
    ui.wait_idle()
    assert not [p for p in peer.inbox.received(IMAGING, mark) if p[2] == AVATAR]
    chat.put(Database.CHATS, chat.chat_id, chat_row(avatar=2))
    chat.image(AVATAR, chat.chat_id)
    ui.press(Button.BACK)


def test_fake_repeated_send_and_revocation(chat, peer, ui):
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open("Same")
    chat.refresh()
    chat.rows(chat.request(GET_MESSAGES), [])
    ui.wait_idle()
    choose_action(ui)
    first = chat.request(SEND)
    chat.result(first)
    chat.open("Same")
    chat.rows(chat.request(GET_MESSAGES), [])
    ui.wait_idle()
    choose_action(ui)
    second = chat.request(SEND)
    assert first[4:20] != second[4:20]
    assert first[20:] == second[20:]
    chat.result(second, 5)
    before = ui.wait_idle()
    chat.put(
        Database.CHAT_MESSAGES, first[4:20], message(chat.chat_id, 1000, "Same", 1)
    )
    assert ui.wait_idle().tobytes() != before.tobytes()

    # Revoking can-send while the Send option is selected must close it.
    chat.open("Do not send")
    ui.press(Button.SELECT)
    chat.put(Database.CHATS, chat.chat_id, chat_row(flags=0))
    ui.wait_idle()
    ui.press(Button.SELECT)
    ui.wait_idle()
    assert [p for p in peer.inbox.received(CHAT) if p[0] == SEND] == [first, second]
    ui.press(Button.BACK, presses=3)


@pytest.fixture
def voice(peer):
    phone = VoicePhone(peer.pebble)
    try:
        yield phone
    finally:
        phone.close()


@pytest.mark.device_types("qemu")
def test_fake_search_outside_cache(chat, voice, ui):
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open()
    chat.refresh()
    chat.rows(chat.request(GET_MESSAGES), [])
    ui.press(Button.BACK)
    ui.wait_idle()
    ui.press(Button.UP)
    ui.wait_idle()
    ui.press(Button.DOWN)
    ui.press(Button.SELECT)
    session = voice.wait_session()
    voice.wait_frames(session, 5)
    # Wait until the listening window accepts a stop click.
    time.sleep(1.3)
    ui.press(Button.SELECT)
    voice.wait_stopped(session)
    voice.send_result(session, ["Y"])
    ui.wait_idle()
    ui.press(Button.SELECT)
    request = chat.request(SEARCH)
    assert request[4:] == b"\x01" + attribute(Attribute.TITLE, "Y")
    other = uuid.uuid4().bytes
    chat.rows(request, [(other, chat_row("Yuki"))])
    ui.wait_idle()
    ui.press(Button.SELECT)
    assert chat.request(GET_MESSAGES)[4:20] == other
    ui.press(Button.BACK, presses=3)


def test_fake_emoji_reply(chat, ui):
    chat.open()
    chat.refresh()
    chat.rows(chat.request(GET_MESSAGES), [])
    ui.wait_idle()
    choose_action(ui, 2)
    ui.wait_idle()
    # The first emoji sends immediately on both the touch grid and button menu.
    ui.press(Button.SELECT)
    sent = chat.request(SEND)
    assert sent[20:] == b"\x00" + chat.chat_id + b"\x01" + attribute(
        Attribute.BODY, "👍"
    )
    chat.result(sent)
    ui.press(Button.BACK, presses=2)


@pytest.mark.requires_config("CONFIG_SERVICE_TOUCH")
@pytest.mark.device_types("qemu")
def test_fake_keyboard_resume_and_send(chat, ui):
    chat.open()
    chat.refresh()
    chat.rows(chat.request(GET_MESSAGES), [])
    width, height = ui.wait_idle().size
    choose_action(ui, 3)
    ui.wait_idle()
    ui.tap(55 * width // 100, height - (108 if width == height else 80))
    ui.press(Button.BACK)
    ui.wait_idle()
    ui.tap(width // 2, height - (44 if width == height else 21))
    ui.wait_idle()
    ui.tap(
        71 * width // 100 if width == height else 90 * width // 100,
        height - (36 if width == height else 14),
    )
    sent = chat.request(SEND)
    assert sent[20:] == b"\x00" + chat.chat_id + b"\x01" + attribute(
        Attribute.BODY, "Y"
    )
    chat.result(sent)
    ui.press(Button.BACK, presses=2)


@pytest.mark.device_types("qemu")
@pytest.mark.parametrize("sync", [True, False])
def test_fake_contact_and_canned_confirmation(chat, peer, ui, sync):
    contact, address = uuid.uuid4().bytes, uuid.uuid4().bytes
    chat.put(
        Database.CONTACTS,
        contact,
        contact
        + bytes(4)
        + b"\x01\x01"
        + attribute(Attribute.TITLE, "Ada")
        + address
        + b"\x01\x01"
        + attribute(39, "+15550000001"),
    )
    chat.put(
        Database.WATCH_APP_PREFS, b"sendTextApp", b"\x01" + contact + address + b"\x01"
    )
    chat.put(
        Database.IOS_NOTIF_PREFS,
        b"com.pebble.sendText",
        bytes(5)
        + b"\x01\x01\x03\x02"
        + attribute(Attribute.TITLE, "Reply")
        + attribute(8, b"Yes!\0No thanks"),
    )
    if sync:
        chat.put(Database.CHATS, chat.chat_id, chat.row)
    ui.launch_app(CHAT_APP_UUID)
    chat.refresh()
    ui.wait_idle()
    if sync:
        # Walk back through the favourite to the list menu.
        ui.press(Button.UP, presses=2)
        ui.wait_idle()
        ui.press(Button.SELECT)
        ui.wait_idle()
    ui.press(Button.SELECT)
    ui.wait_idle()
    choose_action(ui, 1)
    ui.wait_idle()
    ui.press(Button.SELECT)
    ui.wait_idle()
    assert not [p for p in peer.inbox.received(CHAT) if p[0] == SEND]
    ui.press(Button.SELECT)
    sent = chat.request(SEND)
    assert sent[20:] == b"\x01" + contact + b"\x01" + attribute(Attribute.BODY, "Yes!")
    sending = ui.wait_idle()
    chat.result(sent)
    # Only a completely empty history permits confirmation without a row.
    after = ui.wait_idle()
    if sync:
        assert after.tobytes() == sending.tobytes()
    else:
        assert after.tobytes() != sending.tobytes()
    ui.press(Button.BACK, presses=2)


@pytest.mark.requires_config("CONFIG_SERVICE_TOUCH")
@pytest.mark.device_types("qemu")
def test_fake_double_tap_truncated(chat, ui):
    key = uuid.uuid4().bytes
    chat.put(Database.CHAT_MESSAGES, key, message(chat.chat_id, 1000, "Again...", 2))
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open()
    chat.refresh()
    width, height = ui.wait_idle().size
    y = height - (83 if width == height else 61)
    ui.tap(55, y)
    ui.tap(55, y)
    request = chat.request(GET_FULL_TEXT)
    assert request[4:20] == key
    chat.rows(request, [(key, message(chat.chat_id, 1000, "Again and again"))])
    ui.wait_idle()
    ui.press(Button.BACK, presses=3)


NETWORK = b"\xfe"


def test_react_and_delete(chat, peer, ui):
    cached, paged = uuid.uuid4().bytes, uuid.uuid4().bytes
    chat.put(Database.NETWORKS, NETWORK, network_row(actions=[REACT, EDIT, DELETE]))
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.put(Database.CHAT_MESSAGES, cached, message(chat.chat_id, 2000, "New", 1))
    chat.open()
    chat.refresh()
    ui.wait_idle()

    # Reply, React, Edit, Delete.
    ui.press(Button.UP)
    before = ui.wait_idle()
    choose_action(ui, 1)
    ui.wait_idle()
    ui.press(Button.SELECT)
    chat.result(chat.act(REACT, cached, "👍"))
    # The phone updates a cached row.
    body = attribute(Attribute.BODY, "New")
    row = message_row(chat.chat_id, 2000, [body, attribute(60, "👍 2")], 1)
    chat.put(Database.CHAT_MESSAGES, cached, row)
    assert ui.wait_idle().tobytes() != before.tobytes()

    # The watch asks for another one again.
    ui.press(Button.UP)
    page = chat.request(GET_MESSAGES)
    chat.rows(page, [(paged, message(chat.chat_id, 1000, "Old", 1))])
    ui.wait_idle()
    ui.press(Button.UP)
    choose_action(ui, 3)
    ui.wait_idle()
    ui.press(Button.SELECT)
    chat.result(chat.act(DELETE, paged))
    page = chat.request(GET_MESSAGES)
    after = (int.from_bytes(paged, "big") + 1).to_bytes(16, "big")
    assert page[20:45] == struct.pack("<q", 1000) + after + b"\1"
    chat.rows(page, [])
    ui.wait_idle()
    choose_action(ui, 1)
    ui.wait_idle()
    ui.press(Button.SELECT)
    chat.act(REACT, cached, "👍")
    ui.press(Button.BACK, presses=2)


def test_quick_actions_refresh_each_message(chat, ui):
    cached, *paged = (uuid.uuid4().bytes for _ in range(3))
    chat.put(Database.NETWORKS, NETWORK, network_row(actions=[REACT]))
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.put(Database.CHAT_MESSAGES, cached, message(chat.chat_id, 3000, "New", 1))
    chat.open()
    chat.refresh()
    ui.wait_idle()
    ui.press(Button.UP, presses=2)
    page = chat.request(GET_MESSAGES)
    old = [
        (key, message(chat.chat_id, time, "Old", 1))
        for key, time in zip(paged, (2000, 1000))
    ]
    chat.rows(page, old)
    ui.wait_idle()
    acts = []
    for key in paged:
        ui.press(Button.UP)
        choose_action(ui, 1)
        ui.wait_idle()
        ui.press(Button.SELECT)
        acts.append(chat.act(REACT, key, "👍"))
        ui.wait_idle()
    for act in acts:
        chat.result(act)
    for row, time in zip(old, (2000, 1000)):
        page = chat.request(GET_MESSAGES)
        assert struct.unpack_from("<q", page, 20)[0] == time
        chat.rows(page, [row])
    ui.wait_idle()
    ui.press(Button.BACK, presses=2)


def test_no_actions_without_support(chat, peer, ui):
    key = uuid.uuid4().bytes
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.put(Database.CHAT_MESSAGES, key, message(chat.chat_id, 1000, "Hi", 1))
    chat.open()
    chat.refresh()
    ui.wait_idle()
    ui.press(Button.UP)
    # Go to Bottom follows Reply.
    choose_action(ui, 1)
    ui.wait_idle()
    assert not [p for p in peer.inbox.received(CHAT) if p[0] == ACT]
    ui.press(Button.BACK, presses=2)


def test_mark_read_and_unread(chat, peer, ui):
    actions = [MARK_READ, MARK_UNREAD]
    chat.put(Database.NETWORKS, NETWORK, network_row(actions=actions))
    chat.put(Database.CHATS, chat.chat_id, chat_row(unread=2))
    row = message(chat.chat_id, 1000, "Hi")
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, row)
    ui.launch_app(CHAT_APP_UUID)
    chat.refresh()
    ui.wait_idle()
    ui.press(Button.SELECT)
    chat.result(chat.act(MARK_READ, bytes(16)))
    ui.wait_idle()

    # A message that arrives in the open chat isn't read until someone looks.
    row = message(chat.chat_id, 2000, "New")
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, row)
    ui.wait_idle()
    assert len([p for p in peer.inbox.received(CHAT) if p[0] == ACT]) == 1
    ui.press(Button.UP)
    chat.result(chat.act(MARK_READ, bytes(16)))
    chat.put(Database.CHATS, chat.chat_id, chat_row())
    ui.wait_idle()
    ui.press(Button.BACK)
    ui.wait_idle()

    ui.press(Button.SELECT, hold_ms=700)
    ui.wait_idle()
    ui.press(Button.DOWN)
    ui.press(Button.SELECT)
    chat.result(chat.act(MARK_UNREAD, bytes(16)))
    ui.wait_idle()
    ui.press(Button.BACK)


@pytest.mark.requires_config("CONFIG_TOUCH")
def test_hidden_message_is_not_read(chat, peer, ui):
    actions = [MARK_READ, MARK_UNREAD]
    chat.put(Database.NETWORKS, NETWORK, network_row(actions=actions))
    chat.put(Database.CHATS, chat.chat_id, chat_row(unread=1))
    row = message(chat.chat_id, 1000, "Hi")
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, row)
    ui.launch_app(CHAT_APP_UUID)
    chat.refresh()
    ui.wait_idle()
    ui.press(Button.SELECT)
    chat.result(chat.act(MARK_READ, bytes(16)))
    ui.wait_idle()
    # The emoji grid covers the messages.
    choose_action(ui, 2)
    ui.wait_idle()
    row = message(chat.chat_id, 2000, "New")
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, row)
    ui.press(Button.DOWN)
    ui.wait_idle()
    assert len([p for p in peer.inbox.received(CHAT) if p[0] == ACT]) == 1
    ui.press(Button.BACK)
    chat.result(chat.act(MARK_READ, bytes(16)))
    ui.wait_idle()
    # This one is drawn, but nobody has used the watch since.
    row = message(chat.chat_id, 3000, "Newer")
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, row)
    ui.wait_idle()
    assert len([p for p in peer.inbox.received(CHAT) if p[0] == ACT]) == 2
    ui.press(Button.BACK)
    chat.result(chat.act(MARK_READ, bytes(16)))
    ui.press(Button.BACK)


def test_reply_quotes_the_message(chat, ui):
    key = uuid.uuid4().bytes
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.put(Database.CHAT_MESSAGES, key, message(chat.chat_id, 1000, "Hi"))
    chat.open()
    chat.refresh()
    ui.wait_idle()
    ui.press(Button.UP)
    body = attribute(Attribute.BODY, "👍")
    choose_action(ui)
    ui.wait_idle()
    # Emoji follows Dictate Reply and Canned Message.
    ui.press(Button.DOWN, presses=2)
    ui.press(Button.SELECT)
    ui.wait_idle()
    ui.press(Button.SELECT)
    sent = chat.request(SEND)
    target = b"\0" + chat.chat_id
    assert sent[20:] == target + b"\2" + body + attribute(REPLY_TO, key)
    chat.put(Database.CHAT_MESSAGES, sent[4:20], message(chat.chat_id, 2000, "👍", 1))
    chat.result(sent)
    ui.wait_idle()

    # The next one is not a reply.
    choose_action(ui, 2)
    ui.wait_idle()
    ui.press(Button.SELECT)
    sent = chat.request(SEND)
    assert sent[20:] == target + b"\1" + body
    chat.result(sent)
    ui.press(Button.BACK, presses=2)


@pytest.mark.requires_config("CONFIG_TOUCH")
def test_cancelled_reply_leaves_the_draft_alone(chat, ui):
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    row = message(chat.chat_id, 1000, "Hi")
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, row)
    chat.open("Later")
    chat.refresh()
    ui.wait_idle()
    ui.press(Button.UP)
    choose_action(ui)
    ui.wait_idle()
    # Emoji, then back out of the grid.
    ui.press(Button.DOWN, presses=2)
    ui.press(Button.SELECT)
    ui.wait_idle()
    ui.press(Button.BACK)
    ui.wait_idle()
    ui.press(Button.DOWN)
    choose_action(ui)
    sent = chat.request(SEND)
    body = attribute(Attribute.BODY, "Later")
    assert sent[20:] == b"\0" + chat.chat_id + b"\1" + body
    chat.result(sent)
    ui.press(Button.BACK, presses=2)


def test_delivery_and_quote(chat, ui):
    key = uuid.uuid4().bytes
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, message(chat.chat_id, 1000, "Hi"))
    attrs = [attribute(Attribute.BODY, "Hello")]
    shown = []
    chat.open()
    chat.refresh()
    ui.wait_idle()
    # Sent, delivered, seen, then with what it answers.
    for status in range(1, 5):
        if status == 4:
            status, attrs = 3, [*attrs, attribute(QUOTE, "Ada: Shall we meet at noon?")]
        row = message_row(chat.chat_id, 2000, attrs, 1 | status << 2)
        chat.put(Database.CHAT_MESSAGES, key, row)
        shown.append(ui.wait_idle().tobytes())
    assert len(set(shown)) == 4

    # An answer replaces it.
    answer = message(chat.chat_id, 3000, "Yes")
    chat.put(Database.CHAT_MESSAGES, uuid.uuid4().bytes, answer)
    ui.wait_idle()
    ui.press(Button.BACK, presses=2)


def test_archive(chat, ui):
    chat.put(Database.NETWORKS, NETWORK, network_row(actions=[ARCHIVE]))
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open()
    chat.refresh()
    chat.rows(chat.request(GET_MESSAGES), [])
    ui.wait_idle()
    ui.press(Button.SELECT)
    ui.wait_idle()
    # Archive is the last action.
    ui.press(Button.DOWN, presses=9)
    ui.press(Button.SELECT)
    archive = chat.act(ARCHIVE, bytes(16))
    chat.db.delete(Database.CHATS, chat.chat_id)
    chat.result(archive)
    ui.wait_idle()
    ui.press(Button.BACK)


@pytest.mark.platforms("basalt", "emery", "gabbro")
def test_gifs(chat, ui):
    gif = uuid.uuid4().bytes
    chat.put(Database.NETWORKS, NETWORK, network_row(actions=[SEND_GIF]))
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.open()
    chat.refresh()
    chat.rows(chat.request(GET_MESSAGES), [])
    # GIF is the last way to compose, before Go to Bottom and Wallpaper.
    ui.wait_idle()
    ui.press(Button.SELECT)
    ui.wait_idle()
    ui.press(Button.DOWN, presses=9)
    ui.press(Button.UP, presses=2)
    ui.press(Button.SELECT)
    search = chat.request(GIFS)
    assert search[20:] == b"\1" + attribute(Attribute.TITLE, "")
    photo = attribute(58, struct.pack("<BBHH", 1, 4, 90, 60))
    chat.rows(search, [(gif, message_row(chat.chat_id, 1000, [photo], 1))])
    chat.image(PHOTO, gif)
    ui.wait_idle()
    ui.press(Button.SELECT)
    chat.result(chat.act(SEND_GIF, gif))
    ui.wait_idle()
    ui.press(Button.BACK, presses=2)


@pytest.mark.requires_config("CONFIG_SERVICE_TOUCH")
@pytest.mark.device_types("qemu")
def test_edit_with_words_from_phone(chat, ui):
    key = uuid.uuid4().bytes
    chat.put(Database.NETWORKS, NETWORK, network_row(actions=[EDIT]))
    chat.put(Database.CHATS, chat.chat_id, chat.row)
    chat.put(Database.CHAT_MESSAGES, key, message(chat.chat_id, 1000, "Oh ", 1))
    chat.open()
    chat.refresh()
    width, height = ui.wait_idle().size
    ui.press(Button.UP)
    choose_action(ui, 1)
    ui.wait_idle()
    ui.tap(55 * width // 100, height - (108 if width == height else 80))
    words = chat.request(WORDS)
    while words[4:].startswith(b"\3" + attribute(Attribute.TITLE, "")):
        words = chat.request(WORDS)
    assert words[4:] == b"\3" + (
        attribute(Attribute.TITLE, "y")
        + attribute(Attribute.SUBTITLE, "")
        + attribute(Attribute.BODY, "Oh ")
    )
    chat.result(words, attrs=[attribute(Attribute.BODY, "yodel\nyak\nyurt")])
    ui.wait_idle()
    ui.tap(width // 5, height - (134 if width == height else 104))
    ui.wait_idle()
    ui.tap(
        71 * width // 100 if width == height else 90 * width // 100,
        height - (36 if width == height else 14),
    )
    chat.result(chat.act(EDIT, key, "Oh yodel"))
    ui.press(Button.BACK, presses=2)
