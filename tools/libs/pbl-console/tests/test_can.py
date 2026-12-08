# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""CAN frames in console frames, both ways."""

import pytest

can = pytest.importorskip("can")

from pblconsole.can import CHANNEL_CAN, ConsoleBus, decode, encode
from pblconsole.link import ConsoleLink, encode_frame

MESSAGES = [
    can.Message(arbitration_id=0x123, is_extended_id=False, data=b"\x01\x02"),
    can.Message(arbitration_id=0x1ABCDEF0, is_extended_id=True, data=b""),
    can.Message(
        arbitration_id=0x7FF, is_extended_id=False, is_remote_frame=True, dlc=4
    ),
    can.Message(
        arbitration_id=0x5,
        is_extended_id=False,
        is_fd=True,
        bitrate_switch=True,
        data=bytes(range(64)),
    ),
]


def same(a, b):
    return (
        a.arbitration_id == b.arbitration_id
        and a.is_extended_id == b.is_extended_id
        and a.is_remote_frame == b.is_remote_frame
        and a.is_fd == b.is_fd
        and a.bitrate_switch == b.bitrate_switch
        and a.dlc == b.dlc
        and bytes(a.data) == bytes(b.data)
    )


def test_records():
    assert encode(MESSAGES[0]) == b"\x00\x02\x23\x01\x00\x00\x01\x02"
    assert encode(MESSAGES[1])[:2] == b"\x01\x00"
    assert encode(MESSAGES[2]) == b"\x02\x04\xff\x07\x00\x00" + bytes(4)


def test_round_trip():
    payload = b"".join(encode(m) for m in MESSAGES)
    out = decode(payload)
    assert len(out) == len(MESSAGES)
    assert all(same(a, b) for a, b in zip(out, MESSAGES))


def test_remote_frame_then_another():
    payload = b"\x02\x04\xff\x07\x00\x00\xaa\xbb\xcc\xdd" + encode(MESSAGES[0])
    out = decode(payload)
    assert len(out) == 2
    assert same(out[0], MESSAGES[2])
    assert same(out[1], MESSAGES[0])


def test_truncated():
    assert decode(encode(MESSAGES[0])[:-1]) == []


def test_bus_receives():
    link = ConsoleLink("unused")
    bus = ConsoleBus("unused", link=link)
    link.feed(encode_frame(CHANNEL_CAN, 0, encode(MESSAGES[0]) + encode(MESSAGES[1])))
    first = bus.recv(0)
    second = bus.recv(0)
    assert same(first, MESSAGES[0]) and same(second, MESSAGES[1])
    assert bus.recv(0) is None
    bus.shutdown()


class FakeLink:
    def __init__(self):
        self.frames = []
        self.handler = None

    def set_channel(self, channel, handler):
        self.handler = handler

    def send_frame(self, channel, payload):
        self.frames.append((channel, payload))


def test_bus_sends_in_the_background():
    link = FakeLink()
    bus = ConsoleBus("unused", link=link)
    bus.send(MESSAGES[0])
    bus.send(MESSAGES[1])
    bus.shutdown()
    payload = b"".join(p for _, p in link.frames)
    assert all(c == CHANNEL_CAN for c, _ in link.frames)
    assert payload == encode(MESSAGES[0]) + encode(MESSAGES[1])
