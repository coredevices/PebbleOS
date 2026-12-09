# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import argparse
import json
import os
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "sdk" / "tools"))
# After tools, which has the resources package its resources.py would hide.
sys.path.append(str(ROOT / "tools" / "cmake"))

import pebble_build


class TestPackageBuild(unittest.TestCase):
    def _lib(self, tmp, builds, media=None, resos=()):
        for build in builds:
            os.makedirs(os.path.join(tmp, "include", "lib", build))
            os.makedirs(os.path.join(tmp, "resources", build))
        for build, name in resos:
            Path(tmp, "resources", build, f"{name.lower()}.png.{name}.reso").touch()
        lib = {"name": "lib", "path": tmp}
        if media:
            lib["pebble"] = {"resources": {"media": media}}
        return lib

    def test_a_build_takes_the_package_build_of_its_name(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib = self._lib(tmp, ["basalt", "rect-color", "rect-color+mic"])
            self.assertEqual(pebble_build._package_build(lib, "basalt"), "basalt")
            self.assertEqual(
                pebble_build._package_build(lib, "rect-color+mic"), "rect-color+mic"
            )
            self.assertEqual(
                pebble_build._package_build(lib, "rect-color"), "rect-color"
            )

    def test_a_platform_takes_no_other_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib = self._lib(tmp, ["rect-color", "basalt"])
            self.assertIsNone(pebble_build._package_build(lib, "emery"))
            self.assertIsNone(pebble_build._package_build(lib, "rect-bw"))

    def test_a_flexible_build_takes_the_most_of_its_features(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib = self._lib(tmp, ["rect-color", "rect-color+mic", "rect-color+compass"])
            build = pebble_build._package_build(lib, "rect-color+mic+health")
            self.assertEqual(build, "rect-color+mic")
            # Never one that requires what the binary does not.
            self.assertEqual(
                pebble_build._package_build(lib, "rect-color+health"), "rect-color"
            )

    def test_resources_are_those_of_the_package_build(self):
        media = [
            {"name": "ICON", "file": "icon.png", "type": "png"},
            {
                "name": "MIC",
                "file": "mic.png",
                "type": "png",
                "targetPlatforms": ["mic"],
            },
        ]
        with tempfile.TemporaryDirectory() as tmp:
            lib = self._lib(tmp, ["rect-color"], media, [("rect-color", "ICON")])
            resos = pebble_build._package_resources(
                {"libraries": [lib]}, "rect-color+mic"
            )
            self.assertEqual(list(resos), ["ICON"])


class TestChosenPack(unittest.TestCase):
    def test_largest_width_then_height_that_fits(self):
        packs = [((0, 168), "h"), ((200, 0), "w"), ((200, 228), "wh")]
        self.assertEqual(pebble_build._chosen_pack(packs, (144, 168), "d"), "h")
        self.assertEqual(pebble_build._chosen_pack(packs, (200, 180), "d"), "w")
        self.assertEqual(pebble_build._chosen_pack(packs, (260, 260), "d"), "wh")

    def test_default_when_none_fits(self):
        self.assertEqual(
            pebble_build._chosen_pack([((200, 0), "w")], (144, 168), "d"), "d"
        )
        self.assertEqual(pebble_build._chosen_pack([], (144, 168), "d"), "d")

    def test_a_colour_display_gets_a_colour_pack(self):
        packs = [((200, 0), "w")]
        color = [((0, 0), "c"), ((260, 0), "cw")]
        chosen = pebble_build._chosen_pack
        self.assertEqual(chosen(packs, (144, 168), "d", color), "c")
        # Before a pack for a larger display that is not a colour one.
        self.assertEqual(chosen(packs, (200, 228), "d", color), "c")
        self.assertEqual(chosen(packs, (260, 260), "d", color), "cw")
        # None of its size: what a black and white display gets.
        self.assertEqual(chosen(packs, (200, 228), "d", [((260, 0), "cw")]), "w")

    def test_pack_names(self):
        self.assertEqual(
            pebble_build._pack_name((200, 228)), "app_resources~200w~228h.pbpack"
        )
        self.assertEqual(
            pebble_build._pack_name((0, 0), color=True), "app_resources~color.pbpack"
        )
        self.assertEqual(
            pebble_build._pack_name((200, 0), color=True),
            "app_resources~color~200w.pbpack",
        )

    def test_resources_of_a_build_for_both_colour_depths(self):
        self.assertEqual(pebble_build._resource_depths("any-any+mic"), [False, True])
        self.assertEqual(pebble_build._resource_depths("any-color"), [None])
        self.assertEqual(pebble_build._resource_depths("emery"), [None])
        # Those of the build for one depth: black and white by default.
        platform = pebble_build._resource_platform
        self.assertEqual(platform("any-any+mic"), "any-bw+mic")
        self.assertEqual(platform("any-any+mic", False), "any-bw+mic")
        self.assertEqual(platform("rect-any", True), "rect-color")
        self.assertEqual(platform("any-color", True), "any-color")
        self.assertEqual(platform("flint", True), "flint")


class TestResourcePacks(unittest.TestCase):
    """The packs the resources step builds for a flexible binary."""

    def _packs(self, platform, media, files):
        import png

        with tempfile.TemporaryDirectory() as tmp:
            os.makedirs(os.path.join(tmp, "resources"))
            for name, rgb in files.items():
                path = os.path.join(tmp, "resources", name)
                if rgb is None:
                    Path(path).write_bytes(b"raw")
                else:
                    png.from_array([[*rgb] * 8] * 8, "RGB").save(path)
            project = {
                "type": "native",
                "name": "app",
                "project_dir": tmp,
                "build_dir": os.path.join(tmp, "build"),
                "info": {"flexible": True},
                "resources_dir": "resources",
                "resources": list(media),
                "published_media": [],
                "libraries": [],
                "platforms": {platform: {"sdk_version": [5, 0x75], "flexible": True}},
            }
            path = os.path.join(tmp, "project.json")
            with open(path, "w") as f:
                json.dump(project, f)
            cwd = os.getcwd()
            try:
                pebble_build.resources(
                    argparse.Namespace(project=path, platform=platform)
                )
            finally:
                os.chdir(cwd)
            out = os.path.join(tmp, "build", platform)
            with open(os.path.join(out, "resource_packs.json")) as f:
                packs = json.load(f)
            for pack in packs:
                self.assertTrue(os.path.exists(pack.pop("file")))
            self.assertTrue(os.path.exists(os.path.join(out, "app_resources.pbpack")))
            return packs

    IMAGE = ({"type": "bitmap", "name": "IMAGE", "file": "image.png"},)
    RAW = ({"type": "raw", "name": "DATA", "file": "data.bin"},)

    def test_a_colour_pack_of_a_build_for_both_colour_depths(self):
        packs = self._packs("any-any", self.IMAGE, {"image.png": (255, 0, 0)})
        self.assertEqual(
            packs,
            [
                {
                    "name": "app_resources~color.pbpack",
                    "minWidth": 0,
                    "minHeight": 0,
                    "color": True,
                }
            ],
        )

    def test_no_colour_pack_of_what_is_the_same_in_colour(self):
        self.assertEqual(self._packs("any-any", self.RAW, {"data.bin": None}), [])

    def test_no_colour_pack_of_a_build_for_one_colour_depth(self):
        files = {"image.png": (255, 0, 0)}
        self.assertEqual(self._packs("any-color", self.IMAGE, files), [])
        self.assertEqual(self._packs("any-bw", self.IMAGE, files), [])

    def test_colour_packs_for_larger_displays(self):
        files = {
            "image.png": (255, 0, 0),
            "image~200w.png": (0, 255, 0),
            "image~bw.png": (255, 255, 255),
        }
        packs = self._packs("any-any", self.IMAGE, files)
        self.assertEqual(
            [(p["name"], p.get("color", False)) for p in packs],
            # A black and white display of any size gets image~bw.png.
            [
                ("app_resources~color.pbpack", True),
                ("app_resources~color~200w.pbpack", True),
            ],
        )


if __name__ == "__main__":
    unittest.main()
