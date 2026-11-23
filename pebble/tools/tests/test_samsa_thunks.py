# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""How the Samsa thunk generator lays out app types and finds declarations."""

import os
import sys
import unittest

sys.path.insert(
    0, os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "samsa")
)

import clang.cindex as ci
import generate_thunks as gt
from generate_native_sdk import parse_c_decl

SOURCE = """
typedef long long samsa_time_t;
typedef int samsa_time32_t;
typedef struct Layout { unsigned icon; const char *text; } Layout;
typedef struct Slice { Layout layout; samsa_time_t expiration_time; int after; } Slice;
typedef struct Slice32 { Layout layout; samsa_time32_t expiration_time; int after; } Slice32;
int add_slice(Slice slice) __asm__("add_slice__rev121");
int add_slice__pre121(Slice32 slice);
"""


def _parse():
    parse_c_decl.load_library()
    tu = ci.Index.create().parse(
        "t.c",
        args=["-x", "c", "--target=thumbv7m-none-eabi", "-fshort-enums"],
        unsaved_files=[("t.c", SOURCE)],
    )
    cursors = {c.spelling: c for c in tu.cursor.get_children()}
    return cursors


class TestThunks(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.cursors = _parse()

    def test_time_field_is_64_bits(self):
        slice_type = self.cursors["Slice"].type
        code = gt.Gen().g2h(slice_type, "b", "h")
        self.assertIn("memcpy((void *)&((h).expiration_time), (b) + 8, 8);", code)
        # The field after it is where the app has it.
        self.assertIn("(b) + 16", code)
        self.assertNotIn("samsa_rd32s((b) + 8)", code)

    def test_time32_field_of_old_apps(self):
        code = gt.Gen().g2h(self.cursors["Slice32"].type, "b", "h")
        self.assertIn("memcpy((void *)&((h).expiration_time), (b) + 8, 4);", code)
        self.assertIn("(b) + 12", code)

    def test_declarations_by_symbol(self):
        self.assertEqual(gt.symbol(self.cursors["add_slice"]), "add_slice__rev121")
        self.assertEqual(
            gt.symbol(self.cursors["add_slice__pre121"]), "add_slice__pre121"
        )

    def test_superseded_entry_declared_by_revision(self):
        self.assertEqual(
            gt.declared_name({"name": "add_slice", "supersededRevision": 121}),
            "add_slice__pre121",
        )
        self.assertEqual(
            gt.declared_name({"name": "add_slice__rev121"}), "add_slice__rev121"
        )

    def test_superseded_declared_like_its_implementation(self):
        entry = {
            "name": "gmtime",
            "impl": "gmtime_time32",
            "supersededRevision": 121,
            "declaration": "struct pbl_tm *gmtime_time32(const pbl_time32_t *timep)",
        }
        self.assertEqual(
            gt.superseded_declaration(entry),
            "struct tm *gmtime__pre121(const samsa_time32_t *timep);\n",
        )


if __name__ == "__main__":
    unittest.main()
