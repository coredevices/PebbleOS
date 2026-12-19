# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""What the SDK headers leave to the defines of the app build."""

import os
import shutil
import subprocess
import sys
import tempfile
import unittest

root_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir))
repo_dir = os.path.abspath(os.path.join(root_dir, os.pardir, os.pardir))
sys.path.insert(0, root_dir)
sys.path.insert(0, os.path.join(repo_dir, "tools"))

import pebble_sdk_platform as sdk_platform
from cross_compile import tool
from pebble_sdk_platform import pebble_platforms

SDK_INCLUDE = os.path.join(repo_dir, "pebble", "sdk", "include")

SLATE = {
    "version": 1,
    "name": "slate",
    "abi": "armv7m",
    "display": {"width": 240, "height": 240, "shape": "rect", "color": True},
    "limits": dict(pebble_platforms["emery"]["DESCRIPTOR"]["limits"]),
}

GCC = tool("gcc")
# How an app build defines time_t, see pebble_sdk_gcc.py and pebble.cmake.
TIME_T_FLAGS = [
    "-D_TIME_H_",
    "-D_TIME_T_DECLARED",
    "-D__time_t_defined",
    "-Dtime_t=__INT64_TYPE__",
]


@unittest.skipIf(shutil.which(GCC) is None, f"{GCC} is not on PATH")
class TestSdkHeader(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        # What the SDK build generates or copies next to the headers.
        cls.tmp = tempfile.TemporaryDirectory()
        os.makedirs(os.path.join(cls.tmp.name, "src"))
        for name in (
            "message_keys.auto.h",
            os.path.join("src", "resource_ids.auto.h"),
            "pebble_sdk_version.h",
            "pebble_worker_sdk_version.h",
            "pebble_warn_unsupported_functions.h",
            "gcolor_definitions.h",
            "xsffi.h",
        ):
            open(os.path.join(cls.tmp.name, name), "w").close()

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def preprocess(self, build, text, header="pebble.h"):
        """text after the header, as a build of those defines sees it, or
        None and the errors."""
        result = subprocess.run(
            [
                GCC,
                "-std=c11",
                "-E",
                "-P",
                *TIME_T_FLAGS,
                *[f"-D{d}" for d in build["DEFINES"]],
                f"-I{SDK_INCLUDE}",
                f"-I{self.tmp.name}",
                "-x",
                "c",
                "-",
            ],
            input=f'#include "{header}"\n@@@\n{text}\n',
            capture_output=True,
            text=True,
            check=False,
        )
        if result.returncode:
            return None, result.stderr
        return " ".join(result.stdout.split("@@@", 1)[1].split()), result.stderr

    def compile(self, build, text, header="pebble.h", time_t_flags=TIME_T_FLAGS):
        """Whether text after the header compiles in a build of those defines, and its assembly
        or the errors."""
        asm = os.path.join(self.tmp.name, "out.s")
        result = subprocess.run(
            [
                GCC,
                "-mcpu=cortex-m3",
                "-mthumb",
                "-std=c99",
                "-Os",
                *time_t_flags,
                *[f"-D{d}" for d in build["DEFINES"]],
                f"-I{SDK_INCLUDE}",
                f"-I{self.tmp.name}",
                "-S",
                "-o",
                asm,
                "-x",
                "c",
                "-",
            ],
            input=f'#include "{header}"\n{text}\n',
            capture_output=True,
            text=True,
            check=False,
        )
        if result.returncode:
            return False, result.stderr
        with open(asm) as f:
            return True, f.read()

    def expand(self, build, text, header="pebble.h"):
        out, err = self.preprocess(build, text, header)
        self.assertIsNotNone(out, err)
        return out

    def platform_type(self, build):
        return self.expand(build, "PBL_PLATFORM_TYPE_CURRENT")

    def test_platform_type(self):
        for name, platform in pebble_platforms.items():
            self.assertEqual(self.platform_type(platform), "PlatformType" + name.capitalize())

    def test_platform_type_of_a_new_platform(self):
        # The one it is most like: by shape, then colour depth.
        def of(**display):
            desc = dict(SLATE, display=dict(SLATE["display"], **display))
            return self.platform_type(sdk_platform.platform_from_descriptor(desc))

        self.assertEqual(of(), "PlatformTypeEmery")
        self.assertEqual(of(color=False), "PlatformTypeFlint")
        self.assertEqual(of(shape="round"), "PlatformTypeGabbro")
        self.assertEqual(of(shape="round", color=False), "PlatformTypeGabbro")

    def test_platform_type_of_a_flexible_build(self):
        def of(shape, color):
            return self.platform_type(sdk_platform.flexible_build(shape, color))

        self.assertEqual(of("rect", True), "PlatformTypeEmery")
        self.assertEqual(of("rect", False), "PlatformTypeFlint")
        self.assertEqual(of("round", True), "PlatformTypeGabbro")
        self.assertEqual(of("round", "any"), "PlatformTypeGabbro")
        # Asked of the watch.
        self.assertEqual(of("rect", "any"), "platform_get_type()")

    def test_platform_type_of_a_build_for_both_shapes(self):
        # Asked of the watch, so that what goes by it, as ACTION_BAR_WIDTH
        # does, is right on either.
        for color in (True, False, "any"):
            build = sdk_platform.flexible_build("any", color)
            self.assertEqual(self.platform_type(build), "platform_get_type()")
        for platform in pebble_platforms.values():
            self.assertNotIn("PBL_ANY_SHAPE", platform["DEFINES"])
            self.assertNotIn("PBL_ANY_COLOR", platform["DEFINES"])

    def test_colour_depth_and_shape_asked_at_run_time(self):
        for build, text, expected in (
            (("rect", "any"), "COLOR_FALLBACK(c, b)", "(platform_display_is_color() ? (c) : (b))"),
            (("rect", "any"), "PBL_IF_COLOR_ELSE(t, f)", "(platform_display_is_color() ? (t) : (f))"),
            (("rect", "any"), "PBL_IF_BW_ELSE(t, f)", "(!platform_display_is_color() ? (t) : (f))"),
            (("any", True), "PBL_IF_ROUND_ELSE(t, f)", "(platform_display_is_round() ? (t) : (f))"),
            (("any", True), "PBL_IF_RECT_ELSE(t, f)", "(!platform_display_is_round() ? (t) : (f))"),
            (("rect", False), "COLOR_FALLBACK(c, b)", "(b)"),
            (("round", True), "PBL_IF_ROUND_ELSE(t, f)", "(t)"),
        ):
            self.assertEqual(
                self.expand(sdk_platform.flexible_build(*build), text), expected, (build, text)
            )

    def test_the_switch_reads_its_platform_once_where_it_is_asked(self):
        text = "PBL_PLATFORM_SWITCH(PBL_PLATFORM_TYPE_CURRENT, 1, 2, 3, 4, 5, 6, 7)"
        for shape, color in (("any", "any"), ("any", True), ("rect", "any")):
            out = self.expand(sdk_platform.flexible_build(shape, color), text)
            self.assertEqual(out.count("platform_get_type()"), 1, out)
        for platform in pebble_platforms.values():
            self.assertNotIn("platform_get_type", self.expand(platform, text))

    def test_defines_a_build_for_any_display_refuses(self):
        # What goes by them in the preprocessor would be for no display.
        def refused(build):
            return {
                d
                for d in ("PBL_ROUND", "PBL_RECT", "PBL_COLOR", "PBL_BW")
                if self.preprocess(build, f"#ifdef {d}\n#endif")[0] is None
            }

        shape, color = {"PBL_ROUND", "PBL_RECT"}, {"PBL_COLOR", "PBL_BW"}
        self.assertEqual(refused(sdk_platform.flexible_build("any", "any")), shape | color)
        self.assertEqual(refused(sdk_platform.flexible_build("rect", "any")), color)
        self.assertEqual(refused(sdk_platform.flexible_build("any", True)), shape)
        self.assertEqual(refused(sdk_platform.flexible_build("round", False)), set())
        for platform in pebble_platforms.values():
            self.assertEqual(refused(platform), set())

    def test_a_worker_is_not_pointed_at_what_it_lacks(self):
        # The macros of the graphics group are no part of pebble_worker.h.
        build = sdk_platform.flexible_build("any", "any")
        for text in ("PBL_IF_ROUND_ELSE(t, f)", "COLOR_FALLBACK(c, b)"):
            self.assertEqual(self.expand(build, text, "pebble_worker.h"), text)
        with open(os.path.join(SDK_INCLUDE, "pebble_worker.h")) as f:
            worker = f.read()
        self.assertNotIn("PBL_IF_", worker)
        self.assertNotIn("COLOR_FALLBACK", worker)

    def test_run_time_features_are_features(self):
        # A flexible build asks the watch for the features it does not require.
        platform = pebble_platforms["emery"]
        flexible = sdk_platform.flexible_build("rect", True)
        for name, (define, _) in sdk_platform.FEATURES.items():
            macro = f"PBL_IF_{name.upper()}_ELSE"
            if self.expand(platform, macro) == macro:
                continue
            feature = "PlatformFeature" + name.title().replace("_", "")
            self.assertEqual(
                self.expand(flexible, f"{macro}(t, f)"),
                f"(platform_has_feature({feature}) ? (t) : (f))",
            )
            has = define in platform["DEFINES"]
            self.assertEqual(self.expand(platform, f"{macro}(t, f)"), "(t)" if has else "(f)")

    def test_time_t_has_the_width_of_the_abi(self):
        # An app calls the slots that take a 64-bit time_t, which superseded the 32-bit ones.
        for header in ("pebble.h", "pebble_worker.h"):
            ok, out = self.compile(
                pebble_platforms["emery"], "time_t now(void) { return time(NULL); }", header
            )
            self.assertTrue(ok, out)
            self.assertRegex(out, r"\btime__rev121\b")

    def test_another_time_t_width_fails(self):
        for header, kind in (("pebble.h", "app"), ("pebble_worker.h", "worker")):
            ok, out = self.compile(
                pebble_platforms["emery"],
                "",
                header,
                ["-D_TIME_H_", "-D_TIME_T_DECLARED", "-D__time_t_defined", "-Dtime_t=long"],
            )
            self.assertFalse(ok)
            self.assertIn(f"pbl_time_t_size_check_{kind}", out)


if __name__ == "__main__":
    unittest.main()
