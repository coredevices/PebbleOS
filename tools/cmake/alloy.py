# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The framed Alloy runtime resource used for boot installation from a PBZ."""

import io
import os
import struct
import sys
import zlib

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

MAGIC = b"ALLOY01\0"
CHUNK_SIZE = 32768
MAX_ENCODED_SIZE = CHUNK_SIZE + 64
MAX_RUNTIME_SIZE = 2 * 1024 * 1024
HEADER = struct.Struct("<8sIIII")
FRAME = struct.Struct("<III")


def _ensure_pebble_tools():
    for rel in (("pebble", "tools"), ("tools",)):
        path = os.path.join(REPO_ROOT, *rel)
        if path not in sys.path:
            sys.path.insert(0, path)


def pack_runtime(runtime):
    if not runtime or len(runtime) > MAX_RUNTIME_SIZE or len(runtime) % 4:
        raise ValueError("Invalid Alloy runtime size")
    count = (len(runtime) + CHUNK_SIZE - 1) // CHUNK_SIZE
    parts = [HEADER.pack(MAGIC, len(runtime), zlib.crc32(runtime), CHUNK_SIZE, count)]
    for offset in range(0, len(runtime), CHUNK_SIZE):
        raw = runtime[offset : offset + CHUNK_SIZE]
        compressor = zlib.compressobj(9, wbits=-15)
        encoded = compressor.compress(raw) + compressor.flush()
        if len(encoded) > MAX_ENCODED_SIZE:
            raise ValueError("Alloy frame exceeds decoder input buffer")
        parts += [FRAME.pack(len(encoded), len(raw), zlib.crc32(raw)), encoded]
    return b"".join(parts)


def unpack_runtime(payload):
    if len(payload) < HEADER.size:
        raise ValueError("Truncated Alloy header")
    magic, length, checksum, chunk_size, count = HEADER.unpack_from(payload)
    if (
        magic != MAGIC
        or not 0 < length <= MAX_RUNTIME_SIZE
        or length % 4
        or chunk_size != CHUNK_SIZE
        or count != (length + CHUNK_SIZE - 1) // CHUNK_SIZE
    ):
        raise ValueError("Invalid Alloy header")
    offset = HEADER.size
    output = bytearray()
    for _ in range(count):
        if len(payload) - offset < FRAME.size:
            raise ValueError("Truncated Alloy frame")
        encoded_size, raw_size, raw_crc = FRAME.unpack_from(payload, offset)
        offset += FRAME.size
        if (
            not 0 < encoded_size <= MAX_ENCODED_SIZE
            or raw_size != min(CHUNK_SIZE, length - len(output))
            or encoded_size > len(payload) - offset
        ):
            raise ValueError("Invalid Alloy frame size")
        decoder = zlib.decompressobj(wbits=-15)
        try:
            raw = decoder.decompress(
                payload[offset : offset + encoded_size], raw_size + 1
            )
        except zlib.error as error:
            raise ValueError("Invalid Alloy deflate stream") from error
        if (
            len(raw) != raw_size
            or not decoder.eof
            or decoder.unused_data
            or decoder.unconsumed_tail
            or zlib.crc32(raw) != raw_crc
        ):
            raise ValueError("Invalid Alloy frame data")
        output.extend(raw)
        offset += encoded_size
    if offset != len(payload) or zlib.crc32(output) != checksum:
        raise ValueError("Invalid Alloy payload checksum or trailing data")
    return bytes(output)


def append_runtime(resources, runtime, resource_id=None):
    _ensure_pebble_tools()
    from pbpack import ResourcePack

    pack = ResourcePack.deserialize(io.BytesIO(resources), is_system=True)
    pack.finalized = False
    # Builtins and PFS declarations share the system ID namespace after the
    # external resources. Leave their IDs intact and place Alloy above them.
    resource_id = resource_id or len(pack.table_entries) + 1
    if not len(pack.table_entries) < resource_id <= pack.table_size:
        raise ValueError(
            "Alloy resource ID overlaps resources or exceeds table capacity"
        )
    while len(pack.table_entries) + 1 < resource_id:
        pack.add_resource(b"")
        pack.table_entries[-1].offset = len(resources) - pack.content_start
    pack.add_resource(pack_runtime(runtime))
    output = io.BytesIO()
    pack.serialize(output)
    return output.getvalue(), pack.crc, pack.timestamp, len(pack.table_entries)
