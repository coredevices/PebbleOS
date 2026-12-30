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

    def test_a_build_for_another_abi_takes_that_abis(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib = self._lib(tmp, ["rect-color", "rect-color+mic", "rect-color.rv32imc"])
            self.assertEqual(
                pebble_build._package_build(lib, "rect-color+mic.rv32imc"),
                "rect-color.rv32imc",
            )
            # Never code compiled for another ABI.
            first = self._lib(os.path.join(tmp, "first"), ["rect-color"])
            self.assertIsNone(pebble_build._package_build(first, "rect-color.rv32imc"))
            self.assertEqual(
                pebble_build._package_build(lib, "rect-color+mic"), "rect-color+mic"
            )

    def test_a_build_for_another_abi_has_the_resources_of_the_first(self):
        media = [{"name": "ICON", "file": "icon.png", "type": "png"}]
        with tempfile.TemporaryDirectory() as tmp:
            lib = self._lib(tmp, ["rect-color"], media, [("rect-color", "ICON")])
            os.makedirs(os.path.join(tmp, "include", "lib", "rect-color.rv32imc"))
            resos = pebble_build._package_resources(
                {"libraries": [lib]}, "rect-color.rv32imc"
            )
            self.assertEqual(
                list(resos.values()),
                [os.path.join(tmp, "resources", "rect-color", "icon.png.ICON.reso")],
            )


class TestAbiBuilds(unittest.TestCase):
    def _sdk(self, tmp, abis):
        for abi in abis:
            os.makedirs(os.path.join(tmp, abi, "lib"))
            Path(tmp, abi, "lib", "libpebble.a").touch()
        return tmp

    def _builds(self, sdk, asked, platforms=("any", "emery"), libraries=(), flex=True):
        return pebble_build._abi_builds(asked, sdk, list(platforms), libraries, flex)

    def test_an_experimental_abi_is_only_built_when_asked_for(self):
        with tempfile.TemporaryDirectory() as tmp:
            sdk = self._sdk(tmp, ["rv32imc"])
            self.assertEqual(self._builds(sdk, []), {})
            # The flexible binaries alone, each by its name for the ABI.
            self.assertEqual(
                self._builds(sdk, ["rv32imc"], ("any", "rect-color+mic", "emery")),
                {"rv32imc": ["any.rv32imc", "rect-color+mic.rv32imc"]},
            )
            # Nothing to compile for it.
            self.assertEqual(self._builds(sdk, ["rv32imc"], ("emery",)), {})

    def test_what_cannot_be_asked_for(self):
        with tempfile.TemporaryDirectory() as tmp:
            sdk = self._sdk(tmp, ["rv32imc"])
            for asked, flex, message in (
                (["mips"], True, "PEBBLE_ABIS names mips"),
                (["armv7m"], True, "PEBBLE_ABIS names armv7m"),
                (["rv32imc"], False, "only a flexible project"),
            ):
                with self.assertRaisesRegex(pebble_build.ProjectError, message):
                    self._builds(sdk, asked, flex=flex)
            # An SDK without the ABI's library.
            with self.assertRaisesRegex(
                pebble_build.ProjectError, "cannot build for rv32imc"
            ):
                self._builds(self._sdk(os.path.join(tmp, "none"), []), ["rv32imc"])

    def test_a_package_has_to_be_built_for_the_abi(self):
        with tempfile.TemporaryDirectory() as tmp, tempfile.TemporaryDirectory() as lib:
            sdk = self._sdk(tmp, ["rv32imc"])
            os.makedirs(os.path.join(lib, "include", "lib", "any"))
            package = {"name": "lib", "path": lib, "pebble": {}}
            with self.assertRaisesRegex(
                pebble_build.ProjectError, "'lib' is not built for rv32imc"
            ):
                self._builds(sdk, ["rv32imc"], libraries=[package])
            os.makedirs(os.path.join(lib, "include", "lib", "any.rv32imc"))
            self.assertEqual(
                self._builds(sdk, ["rv32imc"], libraries=[package]),
                {"rv32imc": ["any.rv32imc"]},
            )
            # A package without code is of no ABI.
            self.assertEqual(
                self._builds(sdk, ["rv32imc"], libraries=[{"name": "js"}]),
                {"rv32imc": ["any.rv32imc"]},
            )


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
        color = (False, True)
        packs = [((200, 0), "w"), ((0, 0), "c", color), ((260, 0), "cw", color)]
        chosen = pebble_build._chosen_pack
        self.assertEqual(chosen(packs, (144, 168), "d", color), "c")
        # Before a pack for a larger display that is not a colour one.
        self.assertEqual(chosen(packs, (200, 228), "d", color), "c")
        self.assertEqual(chosen(packs, (260, 260), "d", color), "cw")
        # A black and white display gets none of them.
        self.assertEqual(chosen(packs, (260, 260), "d"), "w")
        # None of its size: what a black and white display gets.
        packs = [((200, 0), "w"), ((260, 0), "cw", color)]
        self.assertEqual(chosen(packs, (200, 228), "d", color), "w")

    def test_a_round_display_gets_a_round_pack(self):
        packs = [
            ((0, 0), "c", (False, True)),
            ((0, 0), "r", (True, False)),
            ((0, 0), "rc", (True, True)),
        ]
        chosen = pebble_build._chosen_pack
        self.assertEqual(chosen(packs, (260, 260), "d", (True, True)), "rc")
        self.assertEqual(chosen(packs, (260, 260), "d", (True, False)), "r")
        self.assertEqual(chosen(packs, (200, 228), "d", (False, True)), "c")
        self.assertEqual(chosen(packs, (144, 168), "d"), "d")
        # One for its shape before one for colour displays of every shape.
        self.assertEqual(chosen(packs[:2], (260, 260), "d", (True, True)), "r")

    def test_pack_names(self):
        self.assertEqual(
            pebble_build._pack_name((200, 228)), "app_resources~200w~228h.pbpack"
        )
        self.assertEqual(
            pebble_build._pack_name((0, 0), (False, True)),
            "app_resources~color.pbpack",
        )
        self.assertEqual(
            pebble_build._pack_name((200, 0), (True, True)),
            "app_resources~round~color~200w.pbpack",
        )

    def test_resources_of_a_build_for_more_than_one_kind_of_display(self):
        variants = pebble_build._resource_variants
        self.assertEqual(
            variants("any+mic"),
            [(False, False), (False, True), (True, False), (True, True)],
        )
        self.assertEqual(variants("any-color"), [(False, False), (True, False)])
        self.assertEqual(variants("rect-any"), [(False, False), (False, True)])
        self.assertEqual(variants("rect-bw"), [(False, False)])
        self.assertEqual(variants("emery"), [(False, False)])
        # Those of the build for one kind: rectangular and black and white
        # by default.
        platform = pebble_build._resource_platform
        self.assertEqual(platform("any+mic"), "rect-bw+mic")
        self.assertEqual(platform("any+mic", (True, True)), "round-color+mic")
        self.assertEqual(platform("rect-any", (False, True)), "rect-color")
        self.assertEqual(platform("any-color", (True, True)), "round-color")
        self.assertEqual(platform("rect-color", (True, True)), "rect-color")
        self.assertEqual(platform("flint", (True, True)), "flint")


class TestResourcePacks(unittest.TestCase):
    """The packs the resources step builds for a flexible binary."""

    def _resources(self, tmp, platform, media, files, project_type, libraries=()):
        """Runs the resources step of a project in tmp, and gives where its
        output is."""
        import png

        os.makedirs(os.path.join(tmp, "resources"))
        for name, rgb in files.items():
            path = os.path.join(tmp, "resources", name)
            if rgb is None:
                Path(path).write_bytes(b"raw")
            else:
                png.from_array([[*rgb] * 8] * 8, "RGB").save(path)
        project = {
            "type": project_type,
            "name": "app",
            "project_dir": tmp,
            "build_dir": os.path.join(tmp, "build"),
            "info": {"flexible": True},
            "resources_dir": "resources",
            "resources": list(media),
            "published_media": [],
            "libraries": list(libraries),
            "platforms": {platform: {"sdk_version": [5, 0x75], "flexible": True}},
        }
        path = os.path.join(tmp, "project.json")
        with open(path, "w") as f:
            json.dump(project, f)
        cwd = os.getcwd()
        try:
            pebble_build.resources(argparse.Namespace(project=path, platform=platform))
        finally:
            os.chdir(cwd)
        return os.path.join(tmp, "build", platform)

    def _packs(self, platform, media, files, libraries=()):
        with tempfile.TemporaryDirectory() as tmp:
            out = self._resources(tmp, platform, media, files, "native", libraries)
            with open(os.path.join(out, "resource_packs.json")) as f:
                packs = json.load(f)
            for pack in packs:
                self.assertTrue(os.path.exists(pack.pop("file")))
            self.assertTrue(os.path.exists(os.path.join(out, "app_resources.pbpack")))
            return packs

    def _package(self, tmp, platform, media, files):
        """A Pebble package built for a platform, as an app has it: its
        resources laid out as its dist is."""
        import contextlib
        import io
        import shutil

        src = os.path.join(tmp, "src")
        os.makedirs(src)
        err = io.StringIO()
        with contextlib.redirect_stderr(err):
            out = self._resources(src, platform, media, files, "package")
        self.assertEqual(err.getvalue(), "")
        with open(os.path.join(out, "package_resources.json")) as f:
            resos = json.load(f)
        lib = os.path.join(tmp, "lib")
        os.makedirs(os.path.join(lib, "include", "lib", platform))
        for rel, path in resos:
            os.makedirs(os.path.dirname(os.path.join(lib, "resources", rel)))
            shutil.copy(path, os.path.join(lib, "resources", rel))
        return {
            "name": "lib",
            "path": lib,
            "pebble": {"resources": {"media": list(media)}},
        }, sorted(rel for rel, _ in resos)

    IMAGE = ({"type": "bitmap", "name": "IMAGE", "file": "image.png"},)
    RAW = ({"type": "raw", "name": "DATA", "file": "data.bin"},)

    def test_a_colour_pack_of_a_build_for_both_colour_depths(self):
        packs = self._packs("any", self.IMAGE, {"image.png": (255, 0, 0)})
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

    def test_a_package_brings_what_differs_by_display(self):
        with tempfile.TemporaryDirectory() as tmp:
            files = {"image.png": (255, 0, 0), "image~round~200w.png": (255, 255, 255)}
            _, resos = self._package(tmp, "any", self.IMAGE, files)
            self.assertEqual(
                resos,
                [
                    "any/image.png.IMAGE.reso",
                    # The same image in colour, and a white one on a larger
                    # round display, which is no other in colour.
                    "any/~color/image.png.IMAGE.reso",
                    "any/~round~200w/image.png.IMAGE.reso",
                ],
            )

    def test_a_package_with_one_resource_for_every_display(self):
        for platform, media, files in (
            ("any", self.IMAGE, {"image.png": (0, 0, 0)}),
            ("any", self.RAW, {"data.bin": None}),
            # A build for one kind of display has that kind's.
            ("rect-color", self.IMAGE, {"image.png": (255, 0, 0)}),
        ):
            with tempfile.TemporaryDirectory() as tmp:
                _, resos = self._package(tmp, platform, media, files)
                self.assertEqual(len(resos), 1, resos)

    def test_an_app_has_its_packages_resources_for_each_display(self):
        with tempfile.TemporaryDirectory() as tmp:
            files = {"image.png": (255, 0, 0), "image~round~200w.png": (255, 255, 255)}
            lib, _ = self._package(tmp, "any", self.IMAGE, files)
            # The app has no resource of its own, and so no size of its own.
            packs = self._packs("any", (), {}, [lib])
            self.assertEqual(
                [p["name"] for p in packs],
                [
                    "app_resources~color.pbpack",
                    "app_resources~round~200w.pbpack",
                ],
            )

    def test_an_app_with_a_package_that_is_the_same_on_every_display(self):
        with tempfile.TemporaryDirectory() as tmp:
            lib, _ = self._package(tmp, "any", self.RAW, {"data.bin": None})
            self.assertEqual(self._packs("any", (), {}, [lib]), [])

    def test_no_colour_pack_of_what_is_the_same_in_colour(self):
        self.assertEqual(self._packs("any", self.RAW, {"data.bin": None}), [])

    def test_no_colour_pack_of_a_build_for_one_colour_depth(self):
        files = {"image.png": (255, 0, 0)}
        self.assertEqual(self._packs("any-color", self.IMAGE, files), [])
        self.assertEqual(self._packs("rect-bw", self.IMAGE, files), [])

    def test_colour_packs_for_larger_displays(self):
        files = {
            "image.png": (255, 0, 0),
            "image~200w.png": (0, 255, 0),
            "image~bw.png": (255, 255, 255),
        }
        packs = self._packs("any", self.IMAGE, files)
        self.assertEqual(
            [(p["name"], p.get("color", False)) for p in packs],
            # A black and white display of any size gets image~bw.png.
            [
                ("app_resources~color.pbpack", True),
                ("app_resources~color~200w.pbpack", True),
            ],
        )

    def test_packs_for_round_displays(self):
        files = {"image.png": (255, 255, 255), "image~round.png": (0, 0, 0)}
        packs = self._packs("any", self.IMAGE, files)
        # Black and white in colour too: no pack for colour displays.
        self.assertEqual(
            packs,
            [
                {
                    "name": "app_resources~round.pbpack",
                    "minWidth": 0,
                    "minHeight": 0,
                    "shape": "round",
                }
            ],
        )
        files["image~round~color.png"] = (255, 0, 0)
        packs = self._packs("any", self.IMAGE, files)
        self.assertEqual(
            [p["name"] for p in packs],
            ["app_resources~round.pbpack", "app_resources~round~color.pbpack"],
        )
        self.assertEqual(packs[1]["shape"], "round")
        self.assertTrue(packs[1]["color"])


class TestMaxDisplay(unittest.TestCase):
    def test_a_project_that_does_not_say(self):
        self.assertIsNone(pebble_build._max_display({"flexible": True}))

    def test_what_a_flexible_project_asks_for(self):
        asked = {"width": 400, "height": 0}
        info = {"flexible": True, "maxDisplay": asked}
        self.assertEqual(pebble_build._max_display(info), asked)

    def test_only_a_flexible_project_may_ask(self):
        with self.assertRaises(pebble_build.ProjectError):
            pebble_build._max_display({"maxDisplay": {"width": 400}})

    def test_what_is_not_a_size(self):
        not_sizes = (
            400,
            [400, 240],
            {"width": "400"},
            {"width": -1},
            {"width": True},
            {"width": 70000},
            {"depth": 1},
        )
        for asked in not_sizes:
            info = {"flexible": True, "maxDisplay": asked}
            with self.subTest(asked), self.assertRaises(pebble_build.ProjectError):
                pebble_build._max_display(info)


if __name__ == "__main__":
    unittest.main()
