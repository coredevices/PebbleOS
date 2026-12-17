# Copyright (c) 2025 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import datetime
import re
import struct
import zlib

from intelhex import IntelHex

MAGIC = 0x96F3B83D

# Boot priority bands (bits 63..56 of the header priority field, formerly a
# plain build timestamp). The bootloader boots the valid slot with the highest
# 64-bit value, so bands order as: dev > release > legacy timestamp.
# 0x02-0x7f and 0x81-0xff are reserved for future schemes/overrides.
PRIORITY_BAND_RELEASE = 0x01
PRIORITY_BAND_DEV = 0x80

_RELEASE_TAG_RE = re.compile(r"^v(\d+)(?:\.(\d+))?(?:\.(\d+))?(?:-(?:beta|rc)\d+)?$")


def boot_priority(tag=None, commit_timestamp=None):
    """Compute the boot priority stamped into the pblboot header.

    Exact release tags (vX[.Y[.Z]], optionally -betaN/-rcN) encode the version
    in the high bits with the commit timestamp as tie-break, so the bootloader
    always picks the highest version regardless of build order. Anything else
    is a dev build: a higher band with the build wall-clock time, so the most
    recently built dev image always boots.
    """
    m = _RELEASE_TAG_RE.match(tag) if tag else None
    if m:
        major, minor, patch = (int(x) if x else 0 for x in m.groups())
        if max(major, minor, patch) > 0xFF:
            raise ValueError(f"version components must fit in 8 bits: {tag}")
        if commit_timestamp is None:
            raise ValueError(f"commit timestamp required for release tag: {tag}")
        return (
            (PRIORITY_BAND_RELEASE << 56)
            | (major << 48)
            | (minor << 40)
            | (patch << 32)
            | (commit_timestamp & 0xFFFFFFFF)
        )

    now = datetime.datetime.now(datetime.UTC)
    return (PRIORITY_BAND_DEV << 56) | (int(now.timestamp()) & 0xFFFFFFFF)


def _image(content, offset, priority):
    crc = zlib.crc32(content)
    header = struct.pack("<LLQLLL", MAGIC, 28, priority, offset, len(content), crc)
    return header + b"\xff" * (offset - len(header)) + content


def insert_header_hex(fin, fout, offset, priority):
    ih = IntelHex(fin)
    content = ih.tobinarray().tobytes()

    out_ih = IntelHex()
    out_ih.frombytes(_image(content, offset, priority), offset=ih.minaddr() - offset)
    out_ih.write_hex_file(fout)


def insert_header_bin(fin, fout, offset, priority):
    with open(fin, "rb") as f:
        content = f.read()

    with open(fout, "wb") as f:
        f.write(_image(content, offset, priority))
