# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The jump table of the app ABI, pebble/sdk/exports.tbl."""

import os
import sys
import tempfile
import unittest

root_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir))
sys.path.insert(0, os.path.join(root_dir, "generate_native_sdk"))

from exports_table import read_table
from generate_app_shim import gen_shim_asm
from generate_fw_shim import function_list_entry

TABLE = os.path.join(root_dir, os.pardir, "sdk", "exports.tbl")


class TestExportsTable(unittest.TestCase):
    def read(self, text):
        with tempfile.NamedTemporaryFile("w", suffix=".tbl", delete=False) as f:
            f.write(text)
        try:
            return read_table(f.name)
        finally:
            os.remove(f.name)

    def test_the_table_reads(self):
        slots = read_table(TABLE)
        self.assertEqual([s.index for s in slots], list(range(len(slots))))
        self.assertTrue(all(s.impl_name for s in slots))

    def test_a_slot(self):
        (a, b) = self.read("# comment\n0 0 common foo\n1 3 app bar bar_impl  # why\n")
        self.assertEqual((a.name, a.impl_name, a.added_revision), ("foo", "foo", 0))
        self.assertEqual((b.name, b.impl_name, b.added_revision), ("bar", "bar_impl", 3))
        self.assertTrue(a.declared and not a.app_only)
        self.assertTrue(b.app_only)

    def test_who_sees_it(self):
        slots = self.read(
            "0 0 worker w\n1 0 undeclared u\n2 0 deprecated d\n3 0 removed r\n"
        )
        self.assertEqual([s.declared for s in slots], [True, False, False, False])
        self.assertTrue(slots[0].worker_only)
        self.assertTrue(slots[2].deprecated)
        self.assertTrue(slots[3].removed)

    def test_refused(self):
        for text in (
            "1 0 common foo\n",  # a slot skipped
            "0 0 common foo\n0 0 common bar\n",  # a slot twice
            "0 2 common foo\n1 1 common bar\n",  # a revision going back
            "0 0 common foo\n1 0 app foo\n",  # a function twice
            "0 0 everyone foo\n",  # no such abi
            "0 0 removed foo foo_impl\n",  # an empty slot pointing somewhere
            "0 0 common\n",  # no name
        ):
            with self.assertRaises(ValueError, msg=text):
                self.read(text)


SUPERSEDING = """\
0 51  superseded time  time_time32
1 60  common     other
2 112 common     time  time_impl
"""


class TestSupersede(unittest.TestCase):
    read = TestExportsTable.read

    def test_new_slot_takes_a_symbol_of_its_own(self):
        old, other, new = self.read(SUPERSEDING)
        # The old slot keeps its symbol for binaries built against an older SDK, out of the
        # headers.
        self.assertEqual([s.symbol for s in (old, other, new)], ["time", "other", "time__rev112"])
        self.assertEqual(old.superseded_revision, 112)
        self.assertIsNone(new.superseded_revision)
        self.assertTrue(old.deprecated and not old.declared)
        self.assertTrue(new.declared and not new.deprecated)
        self.assertIn("time__rev112", gen_shim_asm([old, other, new]))

    def test_function_list_marks_superseded(self):
        old, _, new = self.read(SUPERSEDING)
        self.assertEqual(
            function_list_entry(old),
            {"name": "time", "impl": "time_time32", "supersededRevision": 112},
        )
        self.assertEqual(function_list_entry(new), {"name": "time__rev112", "impl": "time_impl"})

    def test_superseded_twice(self):
        slots = self.read(
            "0 51 superseded time a\n1 112 superseded time b\n2 130 common time c\n"
        )
        self.assertEqual([s.symbol for s in slots], ["time", "time__rev112", "time__rev130"])
        self.assertEqual([s.superseded_revision for s in slots], [112, 130, None])

    def test_refused(self):
        for text in (
            "0 51 superseded time a\n",  # superseded by nothing
            "0 51 superseded time a\n1 51 common time b\n",  # superseded at its own revision
            "0 51 common time a\n1 112 common time b\n",  # a function twice, not superseded
            "0 51 superseded time a\n1 112 superseded time b\n",  # the newest superseded
        ):
            with self.assertRaises(ValueError, msg=text):
                self.read(text)


if __name__ == "__main__":
    unittest.main()
