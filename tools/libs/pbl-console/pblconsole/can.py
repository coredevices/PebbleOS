# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The console CAN controller of a device, as a python-can bus.

Its frames travel on console frame channel C, as many as fit in a frame, each
as its flags, its length, its identifier, little-endian, and its data. The
channel of the bus is the console's port or ``socket://`` URL.
"""

import logging
import queue
import struct
import threading
import time

import can

from pblconsole.link import DEFAULT_BAUDRATE, FRAME_MTU, ConsoleError, ConsoleLink

log = logging.getLogger(__name__)

CHANNEL_CAN = b"C"
RECORD = struct.Struct("<BBI")

FLAG_IDE = 1 << 0
FLAG_RTR = 1 << 1
FLAG_FDF = 1 << 2
FLAG_BRS = 1 << 3
FLAG_ESI = 1 << 4


def encode(msg):
    """A record of a python-can message."""
    flags = (
        (FLAG_IDE if msg.is_extended_id else 0)
        | (FLAG_RTR if msg.is_remote_frame else 0)
        | (FLAG_FDF if msg.is_fd else 0)
        | (FLAG_BRS if msg.bitrate_switch else 0)
        | (FLAG_ESI if msg.error_state_indicator else 0)
    )
    # A remote frame carries its length in data bytes, as the device expects
    data = bytes(msg.dlc) if msg.is_remote_frame else bytes(msg.data)
    return RECORD.pack(flags, len(data), msg.arbitration_id) + data


def decode(payload, channel=None):
    """The python-can messages of the records in a frame, up to a bad one."""
    messages = []
    while len(payload) >= RECORD.size:
        flags, length, ident = RECORD.unpack_from(payload)
        rtr = bool(flags & FLAG_RTR)
        if len(payload) < RECORD.size + length:
            break
        messages.append(
            can.Message(
                arbitration_id=ident,
                is_extended_id=bool(flags & FLAG_IDE),
                is_remote_frame=rtr,
                is_fd=bool(flags & FLAG_FDF),
                bitrate_switch=bool(flags & FLAG_BRS),
                error_state_indicator=bool(flags & FLAG_ESI),
                dlc=length,
                data=b"" if rtr else payload[RECORD.size : RECORD.size + length],
                channel=channel,
                check=False,
            )
        )
        payload = payload[RECORD.size + length :]
    return messages


class ConsoleBus(can.BusABC):
    """A device's console CAN controller: ``channel`` is the console's port
    or URL. Frames sent are queued, as on a bus, and go out from a thread,
    as many as fit in a console frame, each console frame waiting for the
    device to take it."""

    def __init__(self, channel, baudrate=DEFAULT_BAUDRATE, link=None, **kwargs):
        self.channel_info = f"PebbleOS console on {channel}"
        self._rx = queue.Queue()
        self._tx = queue.Queue()
        self._own = link is None
        self._link = link or ConsoleLink(channel, baudrate)
        self._link.set_channel(CHANNEL_CAN, self._receive)
        if self._own:
            self._link.open()
        self._channel = channel
        self._sender = threading.Thread(target=self._send_queued, daemon=True)
        self._sender.start()
        super().__init__(channel, **kwargs)

    def _receive(self, payload):
        now = time.time()
        for msg in decode(payload, self._channel):
            msg.timestamp = now
            self._rx.put(msg)

    def _recv_internal(self, timeout):
        try:
            msg = self._rx.get(timeout=timeout)
        except queue.Empty:
            return None, False
        return msg, False

    def _send_queued(self):
        while True:
            record = self._tx.get()
            if record is None:
                return
            payload = record
            # Those queued meanwhile, in the same console frame
            while not self._tx.empty():
                record = self._tx.queue[0]
                if record is None or len(payload) + len(record) > FRAME_MTU:
                    break
                payload += self._tx.get()
            try:
                self._link.send_frame(CHANNEL_CAN, payload)
            except (ConsoleError, OSError) as e:
                log.warning("CAN frames lost: %s", e)

    def send(self, msg, timeout=None):
        record = encode(msg)
        if len(record) > FRAME_MTU:
            raise can.CanOperationError("frame too long")
        self._tx.put(record)

    def flush_tx_buffer(self):
        while True:
            try:
                self._tx.get_nowait()
            except queue.Empty:
                return

    def shutdown(self):
        super().shutdown()
        self._tx.put(None)
        self._sender.join(timeout=5)
        self._link.set_channel(CHANNEL_CAN, None)
        if self._own:
            self._link.close()
