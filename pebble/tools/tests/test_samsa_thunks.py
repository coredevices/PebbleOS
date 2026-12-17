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
from libclang import load_library

SOURCE = """
typedef long long samsa_time_t;
typedef int samsa_time32_t;
typedef struct Layout { unsigned icon; const char *text; } Layout;
typedef struct Slice { Layout layout; samsa_time_t expiration_time; int after; } Slice;
typedef struct Slice32 { Layout layout; samsa_time32_t expiration_time; int after; } Slice32;
int add_slice(Slice slice) __asm__("add_slice__rev121");
int add_slice__pre121(Slice32 slice);
struct tm;
struct tm *gmtime(const samsa_time_t *timep) __asm__("gmtime__rev121");
samsa_time_t start_of_today(void) __asm__("start_of_today__rev121");
"""


def _parse():
    load_library()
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

    def _superseded(self, name):
        entry = {"name": name, "impl": f"{name}_time32", "supersededRevision": 121}
        return gt.superseded_declaration(entry, self.cursors[name], set(self.cursors))

    def test_superseded_declared_like_its_replacement(self):
        # With the time_t of the apps built before, and the types that hold one.
        self.assertEqual(self._superseded("add_slice"), "int add_slice__pre121(Slice32);\n")
        self.assertEqual(
            self._superseded("gmtime"),
            "struct tm *gmtime__pre121(const samsa_time32_t *);\n",
        )
        self.assertEqual(
            self._superseded("start_of_today"),
            "samsa_time32_t start_of_today__pre121(void);\n",
        )


if __name__ == "__main__":
    unittest.main()
