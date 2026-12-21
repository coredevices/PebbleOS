# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import sys
import unittest

root_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir))
sys.path.insert(0, root_dir)

from font.pbf_subset import Pbf, subset_pbf

PBF_PATH = os.path.join(
    root_dir, os.pardir, "apps/normal/resources/base/pbf/EMOJI_14~color.pbf"
)


class TestPbfSubset(unittest.TestCase):
    def setUp(self):
        with open(PBF_PATH, "rb") as f:
            self.data = f.read()
        self.font = Pbf(self.data)

    def test_full_subset_is_unchanged(self):
        self.assertEqual(subset_pbf(self.data, self.font.entries), self.data)

    def test_subset_keeps_glyphs_and_wildcard(self):
        keep = sorted(self.font.entries)[:3]
        sub = Pbf(subset_pbf(self.data, keep + [0x10FFFF]))

        self.assertEqual(set(sub.entries), set(keep) | {self.font.wildcard})
        for cp in keep:
            self.assertEqual(
                sub.glyphs[sub.entries[cp]], self.font.glyphs[self.font.entries[cp]]
            )
        self.assertLess(len(subset_pbf(self.data, keep)), len(self.data))


if __name__ == "__main__":
    unittest.main()
