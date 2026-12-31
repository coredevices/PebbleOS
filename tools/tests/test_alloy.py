# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import io
import os
import sys
import tempfile
import types
import unittest
from unittest import mock

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools", "cmake"))
sys.path.insert(0, os.path.join(REPO_ROOT, "pebble", "tools"))
sys.path.insert(0, os.path.join(REPO_ROOT, "tools"))

import alloy
import firmware
from pbpack import ResourcePack


class TestAlloyPacking(unittest.TestCase):
    def test_pack_unpack_roundtrip_multiframe(self):
        # Exercises multiple 32 KiB chunks plus a partial final chunk.
        raw = bytes((i * 37) & 0xFF for i in range(alloy.CHUNK_SIZE * 2 + 1236))
        packed = alloy.pack_runtime(raw)
        self.assertLess(len(packed), len(raw))
        self.assertEqual(alloy.unpack_runtime(packed), raw)

    def test_rejects_unaligned_empty_and_oversized(self):
        with self.assertRaises(ValueError):
            alloy.pack_runtime(b"")
        with self.assertRaises(ValueError):
            alloy.pack_runtime(b"123")
        with self.assertRaises(ValueError):
            alloy.pack_runtime(b"\x00" * (alloy.MAX_RUNTIME_SIZE + 4))

    def test_rejects_corrupted_header_frame_and_trailing_bytes(self):
        raw = b"ALLOYTEST" * 1024
        packed = bytearray(alloy.pack_runtime(raw))

        bad_magic = bytearray(packed)
        bad_magic[0] ^= 0xFF
        with self.assertRaises(ValueError):
            alloy.unpack_runtime(bytes(bad_magic))

        bad_body = bytearray(packed)
        bad_body[-1] ^= 0x01
        with self.assertRaises(ValueError):
            alloy.unpack_runtime(bytes(bad_body))

        with self.assertRaises(ValueError):
            alloy.unpack_runtime(bytes(packed) + b"\x00")

    def test_append_runtime_preserves_existing_resources_and_places_id(self):
        pack = ResourcePack(is_system=True)
        pack.add_resource(b"res-one")
        pack.add_resource(b"res-two")
        buf = io.BytesIO()
        pack.serialize(buf)

        runtime = bytes(range(256)) * 64
        out_bytes, crc, _, total = alloy.append_runtime(
            buf.getvalue(), runtime, resource_id=5
        )
        self.assertEqual(total, 5)
        self.assertNotEqual(crc, 0)

        reloaded = ResourcePack.deserialize(io.BytesIO(out_bytes), is_system=True)
        self.assertEqual(len(reloaded.table_entries), 5)
        self.assertEqual(reloaded.table_entries[2].length, 0)
        self.assertEqual(reloaded.table_entries[3].length, 0)
        entry = reloaded.table_entries[4]
        start = reloaded.content_start + entry.offset
        self.assertEqual(
            alloy.unpack_runtime(out_bytes[start : start + entry.length]), runtime
        )

    def test_append_runtime_rejects_overlapping_id(self):
        pack = ResourcePack(is_system=True)
        pack.add_resource(b"res-one")
        pack.add_resource(b"res-two")
        buf = io.BytesIO()
        pack.serialize(buf)

        with self.assertRaises(ValueError):
            alloy.append_runtime(buf.getvalue(), b"ABCD", resource_id=2)

    def test_qemu_image_alloy_updates_alloy_and_resources_preserving_fs(self):
        with tempfile.TemporaryDirectory() as tmp:
            spi = os.path.join(tmp, "spi.bin")
            alloy_bin = os.path.join(tmp, "alloy.bin")
            res_bin = os.path.join(tmp, "resources.pbpack")

            base = bytearray(b"\xff" * (32 * 1024 * 1024))
            # Seed bank 1 and filesystem bytes to verify bank 1 is cleared and fs preserved.
            base[0x400000:0x400010] = b"STALE_BANK_1_HDR"
            base[0x600000:0x60000C] = b"KEEP_PFS_123"
            with open(spi, "wb") as f:
                f.write(base)
            with open(alloy_bin, "wb") as f:
                f.write(b"ALLOY_NEW_DATA!!")
            with open(res_bin, "wb") as f:
                f.write(b"RES_NEW_BANK0!!")

            regions = {
                "ALLOY": (0x20000, 0x200000),
                "SYSTEM_RESOURCES_BANK_0": (0x220000, 0x1E0000),
                "SYSTEM_RESOURCES_BANK_1": (0x400000, 0x1E0000),
                "FILESYSTEM": (0x600000, 0x1000000),
            }
            args = types.SimpleNamespace(
                config="unused", alloy=alloy_bin, resources=res_bin, output=spi
            )
            with mock.patch.object(firmware, "_flash_regions", return_value=regions):
                firmware.cmd_qemu_image_alloy(args)

            with open(spi, "rb") as f:
                out = f.read()
            self.assertEqual(out[0x20000:0x20010], b"ALLOY_NEW_DATA!!")
            self.assertEqual(out[0x220000:0x22000F], b"RES_NEW_BANK0!!")
            self.assertEqual(out[0x400000:0x400010], b"\xff" * 16)
            self.assertEqual(out[0x600000:0x60000C], b"KEEP_PFS_123")


if __name__ == "__main__":
    unittest.main()
