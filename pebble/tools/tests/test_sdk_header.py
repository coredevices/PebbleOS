# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""What the SDK header leaves to the defines of the app build."""

import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest
import warnings

root_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir))
sys.path.insert(0, root_dir)
sys.path.insert(0, os.path.join(root_dir, "generate_native_sdk"))

import exports
import pebble_sdk_platform as sdk_platform
from generate_app_header import (
    active_lines,
    any_defines_refused,
    collect_type_renames,
    define_text,
    make_app_header,
)
from pebble_sdk_platform import pebble_platforms

SYMBOLS = os.path.join(root_dir, "generate_native_sdk", "exported_symbols.json")

SLATE = {
    "version": 1,
    "name": "slate",
    "abi": "armv7m",
    "display": {"width": 240, "height": 240, "shape": "rect", "color": True},
    "limits": dict(pebble_platforms["emery"]["DESCRIPTOR"]["limits"]),
}


class Define:
    def __init__(
        self,
        name,
        full_definition,
        selected_by=None,
        sdk_definition=None,
        runtime_feature=None,
        rejected_by=None,
        runtime_call=None,
    ):
        self.name = name
        self.full_definition = full_definition
        self.selected_by = selected_by
        self.sdk_definition = sdk_definition
        self.runtime_feature = runtime_feature
        self.rejected_by = rejected_by
        self.runtime_call = runtime_call


def _defines(exports):
    for e in exports:
        if e["type"] == "group":
            yield from _defines(e["exports"])
        elif e["type"] == "define":
            yield e


def _defined(platform):
    return {d.split("=")[0] for d in platform["DEFINES"]}


class TestDefineText(unittest.TestCase):
    def test_plain(self):
        e = Define("FOO", "#define FOO 1")
        self.assertEqual(define_text(e, shared=True), "#define FOO 1")

    def test_selected(self):
        e = Define(
            "COLOR_FALLBACK", "#define COLOR_FALLBACK(color, bw)   (bw)", "PBL_COLOR"
        )
        self.assertEqual(
            define_text(e, shared=True).splitlines(),
            [
                "#if defined(PBL_COLOR)",
                "#define COLOR_FALLBACK(color, bw) (color)",
                "#else",
                "#define COLOR_FALLBACK(color, bw) (bw)",
                "#endif",
            ],
        )
        # A header of one platform keeps the definition of that platform.
        self.assertEqual(define_text(e, shared=False), e.full_definition)

    def test_feature_asked_at_run_time(self):
        e = Define(
            "PBL_IF_MICROPHONE_ELSE",
            "#define PBL_IF_MICROPHONE_ELSE(if_true, if_false) (if_true)",
            "PBL_MICROPHONE",
            runtime_feature="PlatformFeatureMicrophone",
        )
        self.assertEqual(
            define_text(e, shared=True).splitlines(),
            [
                "#if defined(PBL_MICROPHONE)",
                "#define PBL_IF_MICROPHONE_ELSE(if_true, if_false) (if_true)",
                "#elif defined(PBL_FLEXIBLE)",
                "#define PBL_IF_MICROPHONE_ELSE(if_true, if_false) \\",
                "  (platform_has_feature(PlatformFeatureMicrophone) ? (if_true) : (if_false))",
                "#else",
                "#define PBL_IF_MICROPHONE_ELSE(if_true, if_false) (if_false)",
                "#endif",
            ],
        )

    def test_shape_asked_at_run_time(self):
        e = Define(
            "PBL_IF_ROUND_ELSE",
            "#define PBL_IF_ROUND_ELSE(if_true, if_false) (if_false)",
            "PBL_ROUND",
            rejected_by="PBL_RECT",
            runtime_call="platform_display_is_round()",
        )
        self.assertEqual(
            define_text(e, shared=True).splitlines(),
            [
                "#if defined(PBL_ROUND)",
                "#define PBL_IF_ROUND_ELSE(if_true, if_false) (if_true)",
                "#elif defined(PBL_RECT)",
                "#define PBL_IF_ROUND_ELSE(if_true, if_false) (if_false)",
                "#else",
                "#define PBL_IF_ROUND_ELSE(if_true, if_false) \\",
                "  (platform_display_is_round() ? (if_true) : (if_false))",
                "#endif",
            ],
        )
        self.assertEqual(define_text(e, shared=False), e.full_definition)

    def test_selected_has_to_pick_an_argument(self):
        e = Define("FOO", "#define FOO(a, b) (a + b)", "PBL_COLOR")
        with self.assertRaises(RuntimeError):
            define_text(e, shared=True)

    def test_active_lines(self):
        lines = ["#if defined(A)", "a", "#elif defined(B)", "b", "#else", "c", "#endif"]
        self.assertEqual(active_lines(lines, {"A", "B"}), ["a"])
        self.assertEqual(active_lines(lines, {"B"}), ["b"])
        self.assertEqual(active_lines(lines, set()), ["c"])
        either = [
            "#if defined(A) || defined(B)",
            "a",
            "#elif defined(C)",
            "c",
            "#endif",
        ]
        self.assertEqual(active_lines(either, {"B", "C"}), ["a"])
        self.assertEqual(active_lines(either, {"C"}), ["c"])
        with self.assertRaises(RuntimeError):
            active_lines(["#if A > 1", "a", "#endif"], set())


class TestExportedDefines(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        with open(SYMBOLS) as f:
            cls.defines = {e["name"]: e for e in _defines(json.load(f)["exports"])}

    def test_selectors_are_defines_of_a_platform(self):
        known = {"PBL_COLOR", "PBL_BW", "PBL_RECT", "PBL_ROUND"}
        known |= {define for define, _ in sdk_platform.FEATURES.values()}
        for e in self.defines.values():
            if "selectedBy" in e:
                self.assertIn(e["selectedBy"], known, e["name"])

    def test_a_define_asked_at_run_time_has_both_of_its_defines(self):
        for e in self.defines.values():
            self.assertEqual("runtimeCall" in e, "rejectedBy" in e, e["name"])
            if "rejectedBy" in e:
                self.assertIn(
                    {e["selectedBy"], e["rejectedBy"]},
                    ({"PBL_RECT", "PBL_ROUND"}, {"PBL_COLOR", "PBL_BW"}),
                )

    def _platform_type(self, platform):
        lines = self.defines["PBL_PLATFORM_TYPE_CURRENT"]["sdkDefinition"]
        (line,) = active_lines(lines, _defined(platform))
        return line.split()[-1]

    def test_platform_type(self):
        for name in (
            "aplite",
            "basalt",
            "chalk",
            "diorite",
            "emery",
            "flint",
            "gabbro",
        ):
            self.assertEqual(
                self._platform_type(pebble_platforms[name]),
                "PlatformType" + name.capitalize(),
            )

    def test_platform_type_of_a_new_platform(self):
        # The one it is most like: by shape, then colour depth.
        def of(**display):
            desc = dict(SLATE, display=dict(SLATE["display"], **display))
            return self._platform_type(sdk_platform.platform_from_descriptor(desc))

        self.assertEqual(of(), "PlatformTypeEmery")
        self.assertEqual(of(color=False), "PlatformTypeFlint")
        self.assertEqual(of(shape="round"), "PlatformTypeGabbro")
        self.assertEqual(of(shape="round", color=False), "PlatformTypeGabbro")

    def test_platform_type_of_a_flexible_build(self):
        def of(shape, color):
            return self._platform_type(sdk_platform.flexible_build(shape, color))

        self.assertEqual(of("rect", True), "PlatformTypeEmery")
        self.assertEqual(of("rect", False), "PlatformTypeFlint")
        self.assertEqual(of("round", True), "PlatformTypeGabbro")
        self.assertEqual(of("round", "any"), "PlatformTypeGabbro")
        # Asked of the watch.
        lines = self.defines["PBL_PLATFORM_TYPE_CURRENT"]["sdkDefinition"]
        build = sdk_platform.flexible_build("rect", "any")
        (line,) = active_lines(lines, _defined(build))
        self.assertTrue(line.endswith(" platform_get_type()"))

    def test_colour_depth_asked_at_run_time(self):
        for name, first, call in (
            ("COLOR_FALLBACK", "color", "platform_display_is_color()"),
            ("PBL_IF_COLOR_ELSE", "if_true", "platform_display_is_color()"),
            ("PBL_IF_BW_ELSE", "if_true", "!platform_display_is_color()"),
        ):
            e = self.defines[name]
            self.assertEqual(e["runtimeCall"], call, name)
            self.assertEqual(
                e["selectedBy"], "PBL_BW" if call.startswith("!") else "PBL_COLOR"
            )

    def test_platform_type_of_a_build_for_both_shapes(self):
        # Asked of the watch, so that what goes by it, as ACTION_BAR_WIDTH
        # does, is right on either.
        lines = self.defines["PBL_PLATFORM_TYPE_CURRENT"]["sdkDefinition"]
        for color in (True, False, "any"):
            build = sdk_platform.flexible_build("any", color)
            (line,) = active_lines(lines, _defined(build))
            self.assertTrue(line.endswith(" platform_get_type()"))
        for platform in pebble_platforms.values():
            self.assertNotIn("PBL_ANY_SHAPE", _defined(platform))
            self.assertNotIn("PBL_ANY_COLOR", _defined(platform))

    def test_the_switch_reads_its_platform_once_where_it_is_asked(self):
        # PBL_PLATFORM_TYPE_CURRENT is a call there, and the firmware's
        # definition has its platform in every comparison.
        lines = self.defines["PBL_PLATFORM_SWITCH_DEFAULT"]["sdkDefinition"]
        for shape, color in (("any", "any"), ("any", True), ("rect", "any")):
            build = sdk_platform.flexible_build(shape, color)
            text = " ".join(active_lines(lines, _defined(build)))
            self.assertEqual(text.count("(PLAT)"), 1)
            self.assertEqual(text.count("_pbl_plat =="), 7)
        plain = active_lines(lines, set())
        self.assertEqual(" ".join(plain).count("(PLAT) =="), 7)
        for build in (
            sdk_platform.flexible_build("rect", True),
            sdk_platform.flexible_build("round", True),
            *pebble_platforms.values(),
        ):
            self.assertEqual(active_lines(lines, _defined(build)), plain)
        for name in ("ACTION_BAR_WIDTH", "STATUS_BAR_LAYER_HEIGHT"):
            self.assertNotIn("sdkDefinition", self.defines[name])

    def test_defines_a_build_for_any_display_refuses(self):
        # What goes by them in the preprocessor would be for no display.
        def refused(build):
            lines = []
            for chain in any_defines_refused("app").split("#endif\n"):
                lines += active_lines(chain.splitlines(), _defined(build))
            return {name for line in lines for name in line.split("//")[0].split()[3:]}

        shape, color = {"PBL_ROUND", "PBL_RECT"}, {"PBL_COLOR", "PBL_BW"}
        self.assertEqual(
            refused(sdk_platform.flexible_build("any", "any")), shape | color
        )
        self.assertEqual(refused(sdk_platform.flexible_build("rect", "any")), color)
        self.assertEqual(refused(sdk_platform.flexible_build("any", True)), shape)
        self.assertEqual(refused(sdk_platform.flexible_build("round", False)), set())
        for platform in pebble_platforms.values():
            self.assertEqual(refused(platform), set())

    def test_a_worker_is_not_pointed_at_what_it_lacks(self):
        # The macros of the graphics group are no part of pebble_worker.h.
        lines = self.defines["PBL_PLATFORM_TYPE_CURRENT"]["sdkDefinition"]
        for text in ("\n".join(lines), any_defines_refused("worker")):
            self.assertNotIn("PBL_IF_", text)
            self.assertNotIn("COLOR_FALLBACK", text)
        self.assertIn("PBL_IF_ROUND_ELSE()", any_defines_refused("app"))

    def test_run_time_features_are_features(self):
        # PlatformFeature<Name> counts the features in the table's order.
        names = [n.replace("_", "") for n in sdk_platform.FEATURES]
        for e in self.defines.values():
            if "runtimeFeature" in e:
                feature = e["runtimeFeature"].replace("PlatformFeature", "").lower()
                self.assertIn(feature, names, e["name"])
                self.assertEqual(
                    sdk_platform.FEATURES[
                        list(sdk_platform.FEATURES)[names.index(feature)]
                    ][0],
                    e["selectedBy"],
                )


# How an app build defines time_t, see pebble_sdk_gcc.py and pebble.cmake.
TIME_T_FLAGS = ["-D_TIME_H_", "-D_TIME_T_DECLARED", "-D__time_t_defined"]
APP_CFLAGS = ["-mcpu=cortex-m3", "-mthumb", "-std=c99", "-Os"]


def app_gcc():
    """The compiler of an app build, whose C library the header is for: arm-none-eabi-gcc on PATH,
    see pebble_sdk_gcc.py, else the one of the pebble tool's current SDK."""
    found = shutil.which("arm-none-eabi-gcc")
    if found:
        return found
    data_home = os.environ.get("XDG_DATA_HOME") or os.path.expanduser("~/.local/share")
    for sdk_dir in (
        os.path.expanduser("~/Library/Application Support/Pebble SDK"),
        os.path.expanduser("~/.pebble-sdk"),
        os.path.join(data_home, "pebble-sdk"),
    ):
        gcc = os.path.join(
            sdk_dir,
            "SDKs",
            "current",
            "toolchain",
            "arm-none-eabi",
            "bin",
            "arm-none-eabi-gcc",
        )
        if os.access(gcc, os.X_OK):
            return gcc
    return None


# A function superseded at revision 20, whose new entry has an attribute.
STAMP_EXPORTS = {
    "revision": "20",
    "files": [],
    "exports": [
        {
            "type": "group",
            "name": "Stamp",
            "exports": [
                {
                    "type": "function",
                    "name": "stamp",
                    "implName": "stamp_time32",
                    "addedRevision": "10",
                    "supersededRevision": "20",
                },
                {"type": "function", "name": "stamp", "addedRevision": "20"},
            ],
        }
    ],
}
STAMP = "__attribute__((__pure__)) time_t stamp(time_t *t)"
STAMP_TIME32 = "__attribute__((__pure__)) pbl_time32_t stamp_time32(pbl_time32_t *t)"


def _stamp_exports(shared):
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
        json.dump(STAMP_EXPORTS, f)
    try:
        _, tree = exports.parse_export_file(
            f.name, False, frozen_revision=None if shared else 15
        )
    finally:
        os.unlink(f.name)

    def define(e):
        if isinstance(e, exports.FunctionExport):
            e.full_definition = STAMP if e.added_revision == 20 else STAMP_TIME32
            if e.declared_as is not None:
                e.declared_definition = STAMP

    exports.walk_tree(tree, define)
    return tree


def _header(shared, tree=()):
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "pebble.h")
        make_app_header(list(tree), out, "app", None, shared=shared)
        with open(out) as f:
            return f.read()


def _check(size):
    return (
        f"typedef char pbl_time_t_size_check_app[(sizeof(time_t) == {size}) ? 1 : -1];"
    )


class TestTimeTSize(unittest.TestCase):
    def test_check_is_the_width_of_the_abi(self):
        self.assertIn(_check(8), _header(shared=True))
        self.assertIn(_check(4), _header(shared=False))

    def test_time32_is_time_t_only_on_frozen_platforms(self):
        self.assertEqual(collect_type_renames([], True)["pbl_time32_t"], "int32_t")
        self.assertEqual(collect_type_renames([], False)["pbl_time32_t"], "time_t")

    def test_superseded_function_declarations(self):
        self.assertIn(
            '__attribute__((__pure__)) time_t stamp(time_t *t) __asm__("stamp__rev20");',
            _header(True, _stamp_exports(True)),
        )
        # Declared like the new entry, for the old slot.
        self.assertIn(
            "\n__attribute__((__pure__)) time_t stamp(time_t *t);",
            _header(False, _stamp_exports(False)),
        )


class TestHeaderCompiles(unittest.TestCase):
    """The header, with an asm-labelled declaration, compiled the way an app build does."""

    @classmethod
    def setUpClass(cls):
        cls.gcc = app_gcc()
        if cls.gcc is None:
            reason = "no app toolchain (arm-none-eabi-gcc) on PATH or in a Pebble SDK"
            warnings.warn(f"pebble.h is not compiled: {reason}", stacklevel=1)
            raise unittest.SkipTest(reason)

    def _compile(self, shared, flags):
        """Whether an app calling stamp() compiles, and its assembly."""
        with tempfile.TemporaryDirectory() as d:
            with open(os.path.join(d, "pebble.h"), "w") as f:
                f.write(_header(shared, _stamp_exports(shared)))
            # Headers the SDK ships next to it.
            for name in ("pebble_warn_unsupported_functions.h", "pebble_sdk_version.h"):
                open(os.path.join(d, name), "w").close()
            src = os.path.join(d, "app.c")
            with open(src, "w") as f:
                f.write(
                    '#include "pebble.h"\ntime_t now(void) { return stamp(NULL); }\n'
                )
            asm = os.path.join(d, "app.s")
            result = subprocess.run(
                [self.gcc, *APP_CFLAGS, "-DPBL_COLOR", "-DPBL_RECT", f"-I{d}"]
                + [*flags, "-S", "-o", asm, src],
                capture_output=True,
                text=True,
                check=False,
            )
            if result.returncode != 0:
                return False, result.stderr
            with open(asm) as f:
                return True, f.read()

    def test_sdk_time_t(self):
        ok, out = self._compile(True, [*TIME_T_FLAGS, "-Dtime_t=__INT64_TYPE__"])
        self.assertTrue(ok, out)
        self.assertRegex(out, r"\bstamp__rev20\b")
        ok, out = self._compile(False, [*TIME_T_FLAGS, "-Dtime_t=long"])
        self.assertTrue(ok, out)
        self.assertRegex(out, r"\bstamp\b")
        self.assertNotIn("__rev", out)

    def test_another_width_fails(self):
        ok, out = self._compile(True, [*TIME_T_FLAGS, "-Dtime_t=long"])
        self.assertFalse(ok)
        self.assertIn("pbl_time_t_size_check_app", out)
        ok, out = self._compile(False, [*TIME_T_FLAGS, "-Dtime_t=__INT64_TYPE__"])
        self.assertFalse(ok)
        self.assertIn("pbl_time_t_size_check_app", out)


if __name__ == "__main__":
    unittest.main()
