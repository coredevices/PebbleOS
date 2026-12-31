# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""A scriptable Chat v1 phone. Tests control reply order and cache delivery."""

import struct
import uuid

from pebble_harness.blobdb import Attribute, BlobDB, Status, attribute

CHAT, IMAGING = 0x37, 0x35
APP_OPENED, GET_MESSAGES, GET_FULL_TEXT, SEND, SEARCH, FIND_CHAT = range(1, 7)
ACT, WORDS, GIFS = range(8, 11)
MESSAGES, CHATS, RESULT, OPEN_CHAT = range(0x81, 0x85)
REACT, EDIT, DELETE, ARCHIVE, SEND_GIF, MARK_READ, MARK_UNREAD = range(1, 8)
REPLY_TO, QUOTE = 61, 62
AVATAR, PHOTO = 2, 3
NEWEST = (1 << 63) - 1


def chat_row(title="Ada", *, avatar=None, flags=2, unread=0):
    attrs = [attribute(Attribute.TITLE, title)]
    if avatar is not None:
        attrs.append(attribute(57, struct.pack("<I", avatar)))
    header = struct.pack("<BBBHB", 1, 0xFE, flags, unread, len(attrs))
    return header + b"".join(attrs)


def message(chat_id, timestamp, body, flags=0):
    return message_row(chat_id, timestamp, [attribute(Attribute.BODY, body)], flags)


def message_row(chat_id, timestamp, attrs, flags=0):
    header = struct.pack("<qBB", timestamp, flags, len(attrs))
    return b"\x01" + chat_id + header + b"".join(attrs)


def network_row(title="Net", actions=()):
    attrs = [
        attribute(Attribute.TITLE, title),
        attribute(55, bytes([len(actions), *actions])),
    ]
    return bytes([1, len(attrs)]) + b"".join(attrs)


class FakeChat:
    def __init__(self, phone):
        self.phone = phone
        self.db = BlobDB(phone)
        self.writes = {}
        self.chat_id = uuid.uuid4().bytes
        self.row = chat_row()
        self.token = 0
        self.marks = {}

    def put(self, db, key, value):
        assert self.db.insert(db, key, value) == Status.SUCCESS
        self.writes[db, key] = None

    def close(self):
        for db, key in reversed(self.writes):
            self.db.delete(db, key)

    def request(self, cmd):
        packet, self.marks[cmd] = self.phone.inbox.next(
            CHAT, lambda p: p[0] == cmd, since=self.marks.get(cmd, 0)
        )
        assert 5 <= len(packet) <= 656 and packet[1] == 1 and packet[2:4] != bytes(2)
        return packet

    def result(self, request, status=0, attrs=()):
        header = bytes([RESULT]) + request[1:4] + bytes([status, len(attrs)])
        self.phone.send(CHAT, header + b"".join(attrs))

    def act(self, action, target, body=None):
        request = self.request(ACT)
        attrs = b"\0" if body is None else b"\1" + attribute(Attribute.BODY, body)
        assert request[4:] == bytes([action]) + self.chat_id + target + attrs
        return request

    def open(self, draft=b"", *, status=0):
        self.token += 1
        header = struct.pack("<BBH", OPEN_CHAT, 1, self.token)
        target = self.chat_id + struct.pack("<H", len(self.row)) + self.row
        self.phone.send(
            CHAT, header + target + b"\x01" + attribute(Attribute.BODY, draft)
        )
        assert self.request(RESULT) == bytes([RESULT]) + header[1:] + bytes([status, 0])

    def refresh(self):
        request = self.request(APP_OPENED)
        assert request[4:] == b"\0"
        self.result(request)

    def rows(self, request, entries, *, more=False):
        command = request[0]
        if command == GET_MESSAGES:
            assert request[4:20] == self.chat_id
            assert len(entries) <= request[44] and request[45:] == b"\0"
        elif command == GIFS:
            assert request[4:20] == self.chat_id and not more
        elif command == GET_FULL_TEXT:
            assert len(entries) == 1 and not more
            assert request[4:] == entries[0][0] + b"\0"
        else:
            assert command in (SEARCH, FIND_CHAT) and not more
        chats = command in (SEARCH, FIND_CHAT)
        packet = bytes([CHATS if chats else MESSAGES]) + request[1:4]
        if not chats:
            packet += bytes([more])
        packet += bytes([len(entries)])
        for key, value in entries:
            packet += struct.pack("<H", 16 + len(value)) + key + value
        assert len(packet) + 1 <= 2044
        self.phone.send(CHAT, packet + b"\0")

    def image(self, kind, key, *, index=0, missing=False):
        request, self.marks[kind, key] = self.phone.inbox.next(
            IMAGING,
            lambda p: p[0] == 1 and p[2] == kind and p[8:24] == key,
            since=self.marks.get((kind, key), 0),
        )
        token, fmt, width, height = struct.unpack_from("<BxBHH", request, 1)
        assert request[24:] == (bytes([index]) if kind == PHOTO else b"")
        assert 0 < width <= 300 and 0 < height <= 300
        flags = kind << 4
        if missing:
            self.phone.send(IMAGING, struct.pack("<BBBIH", 2, token, flags | 7, 0, 0))
            return
        stride = ((width + 31) // 32 * 4, width, (width + 1) // 2)[fmt]
        palette = b"\xff\xc0" if fmt == 2 else b""
        pixels = bytes([(0x55, 0xDF, 0x01)[fmt]]) * (height * stride)
        assert len(pixels) <= 40960
        metadata = struct.pack("<HHBB", width, height, fmt, len(palette)) + palette
        for offset in range(0, len(pixels), 512):
            chunk = pixels[offset : offset + 512]
            bits = flags | (offset == 0) | ((offset + len(chunk) == len(pixels)) << 1)
            header = struct.pack("<BBBIH", 2, token, bits, offset, len(chunk))
            self.phone.send(IMAGING, header + metadata + chunk)
            metadata = b""
