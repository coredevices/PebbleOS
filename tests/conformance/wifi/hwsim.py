# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Radios of mac80211_hwsim, made in the caller's network namespace over generic netlink."""

import os
import socket
import struct
import time
from pathlib import Path

NETLINK_GENERIC = 16
GENL_ID_CTRL = 0x10
CTRL_CMD_GETFAMILY = 3
CTRL_ATTR_FAMILY_ID = 1
CTRL_ATTR_FAMILY_NAME = 2
NLM_F_REQUEST = 0x1
NLM_F_ACK = 0x4
NLMSG_ERROR = 2

HWSIM_CMD_NEW_RADIO = 4
HWSIM_ATTR_CHANNELS = 9
HWSIM_ATTR_DESTROY_RADIO_ON_CLOSE = 16
HWSIM_ATTR_RADIO_NAME = 17


def _attr(kind, data):
    hdr = struct.pack("=HH", 4 + len(data), kind)
    return hdr + data + b"\0" * ((4 - len(data) % 4) % 4)


def _attrs(data):
    out = {}
    while len(data) >= 4:
        length, kind = struct.unpack("=HH", data[:4])
        out[kind & 0x3FFF] = data[4:length]
        data = data[(length + 3) & ~3 :]
    return out


class Hwsim:
    """Radios that last as long as this object's socket."""

    def __init__(self):
        self._sock = socket.socket(socket.AF_NETLINK, socket.SOCK_RAW, NETLINK_GENERIC)
        self._sock.bind((0, 0))
        self._seq = 0
        reply = self._request(
            GENL_ID_CTRL,
            CTRL_CMD_GETFAMILY,
            _attr(CTRL_ATTR_FAMILY_NAME, b"MAC80211_HWSIM\0"),
            ack=False,
        )
        self._family = struct.unpack("=H", _attrs(reply)[CTRL_ATTR_FAMILY_ID][:2])[0]
        self._count = 0

    def _request(self, family, cmd, attrs, ack=True):
        self._seq += 1
        payload = struct.pack("=BBH", cmd, 1, 0) + attrs
        flags = NLM_F_REQUEST | (NLM_F_ACK if ack else 0)
        msg = (
            struct.pack("=IHHII", 16 + len(payload), family, flags, self._seq, 0)
            + payload
        )
        self._sock.send(msg)
        while True:
            data = self._sock.recv(65536)
            length, kind, _, seq, _ = struct.unpack("=IHHII", data[:16])
            if seq != self._seq:
                continue
            if kind == NLMSG_ERROR:
                err = struct.unpack("=i", data[16:20])[0]
                if err < 0:
                    raise OSError(-err, os.strerror(-err))
                return err
            return data[20:length]

    def radio(self, channels=1):
        """A new radio: its wireless interface's name."""
        name = f"pbl{os.getpid() % 10000}r{self._count}"
        self._count += 1
        self._request(
            self._family,
            HWSIM_CMD_NEW_RADIO,
            _attr(HWSIM_ATTR_RADIO_NAME, name.encode())
            + _attr(HWSIM_ATTR_CHANNELS, struct.pack("=I", channels))
            + _attr(HWSIM_ATTR_DESTROY_RADIO_ON_CLOSE, b""),
        )
        net = Path(f"/sys/class/ieee80211/{name}/device/net")
        deadline = time.monotonic() + 5
        while time.monotonic() < deadline:
            ifaces = list(net.glob("*")) if net.exists() else []
            if ifaces:
                return ifaces[0].name
            time.sleep(0.05)
        raise TimeoutError(f"interface of {name}")

    def close(self):
        self._sock.close()
