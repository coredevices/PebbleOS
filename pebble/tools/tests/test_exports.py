# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import json
import os
import sys
import tempfile
import unittest
from functools import cmp_to_key

root_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir))
sys.path.insert(0, os.path.join(root_dir, "generate_native_sdk"))

import exports
from generate_app_header import function_declaration
from generate_fw_shim import function_list_entry

EXPORTS = {
    "revision": "112",
    "files": [],
    "exports": [
        {
            "type": "group",
            "name": "Time",
            "exports": [
                {
                    "type": "function",
                    "name": "time",
                    "implName": "time_time32",
                    "addedRevision": "51",
                    "supersededRevision": "112",
                },
                {
                    "type": "function",
                    "name": "time",
                    "implName": "time_impl",
                    "addedRevision": "112",
                },
                {"type": "function", "name": "other", "addedRevision": "60"},
                {
                    "type": "function",
                    "name": "glance",
                    "implName": "glance_time32",
                    "addedRevision": "83",
                    "supersededRevision": "112",
                    "stubReturn": "1",
                },
                {
                    "type": "function",
                    "name": "glance",
                    "addedRevision": "112",
                    "stubReturn": "1",
                },
            ],
        }
    ],
}


def _parse(definitions, frozen_revision=None, internal=False):
    with tempfile.NamedTemporaryFile("w", suffix=".json", delete=False) as f:
        json.dump(definitions, f)
    try:
        _, tree = exports.parse_export_file(
            f.name, internal, frozen_revision=frozen_revision
        )
    finally:
        os.unlink(f.name)
    functions = []
    exports.walk_tree(
        tree,
        lambda e: (
            functions.append(e)
            if isinstance(e, (exports.FunctionExport, exports.StubbedFunctionExport))
            else None
        ),
    )
    return functions


def _functions(frozen_revision=None, internal=False):
    return _parse(EXPORTS, frozen_revision, internal)


def _with(revision, *entries):
    return {
        "revision": str(revision),
        "files": [],
        "exports": [{"type": "group", "name": "G", "exports": list(entries)}],
    }


def _declared(functions):
    """Names that end up declared in pebble.h."""
    return sorted(
        f.name
        for f in functions
        if not f.deprecated
        and not f.skip_definition
        and not getattr(f, "removed", False)
    )


def _table(functions):
    """Jump table order, as the generator lays it out, by shim symbol."""
    table = [f for f in functions if isinstance(f, exports.FunctionExport)]

    def cmp(x, y):
        a = (x.added_revision, x.sort_name)
        b = (y.added_revision, y.sort_name)
        return (a > b) - (a < b)

    return [(f.symbol, f.impl_name) for f in sorted(table, key=cmp_to_key(cmp))]


def _get(functions, name, revision):
    return next(f for f in functions if f.name == name and f.added_revision == revision)


class TestSupersede(unittest.TestCase):
    def test_current_platform(self):
        functions = _functions()
        self.assertEqual(_declared(functions), ["glance", "other", "time"])
        # The old slots keep their place and symbol for existing apps and
        # objects, out of the headers.
        self.assertEqual(
            _table(functions),
            [
                ("time", "time_time32"),
                ("other", "other"),
                ("glance", "glance_time32"),
                ("glance__rev112", "glance"),
                ("time__rev112", "time_impl"),
            ],
        )

    def test_declaration_binds_new_symbol(self):
        new_time = _get(_functions(), "time", 112)
        new_time.full_definition = "time_t time_impl(time_t *tloc)"
        self.assertEqual(
            function_declaration(new_time),
            'time_t time(time_t *tloc) __asm__("time__rev112");',
        )
        other = _get(_functions(), "other", 60)
        other.full_definition = "void other(void)"
        self.assertEqual(function_declaration(other), "void other(void);")

    def test_asm_label_after_parameters(self):
        new_time = _get(_functions(), "time", 112)
        new_time.full_definition = "PBL_PURE_FUNC time_t time_impl(time_t *tloc)"
        self.assertEqual(
            function_declaration(new_time),
            'PBL_PURE_FUNC time_t time(time_t *tloc) __asm__("time__rev112");',
        )
        # Whether it expands to an attribute or not, it would precede the label.
        for trailing in ("PBL_PURE_FUNC", "__attribute__((__pure__))"):
            new_time.full_definition = f"time_t time_impl(time_t *tloc) {trailing}"
            with self.assertRaisesRegex(RuntimeError, "after its parameters"):
                function_declaration(new_time)

    def test_frozen_declaration_is_the_replacement_one(self):
        old_time = _get(_functions(frozen_revision=89), "time", 51)
        old_time.full_definition = "pbl_time32_t time_time32(pbl_time32_t *tloc)"
        old_time.declared_definition = "time_t time_impl(time_t * tloc)"
        self.assertEqual(function_declaration(old_time), "time_t time(time_t * tloc);")

    def test_frozen_declaration_differing_beyond_time_t(self):
        old_time = _get(_functions(frozen_revision=89), "time", 51)
        old_time.full_definition = "pbl_time32_t time_time32(pbl_time32_t *tloc)"
        old_time.declared_definition = "time_t time_impl(time_t *tloc, int flags)"
        with self.assertRaisesRegex(RuntimeError, "its own declaration"):
            function_declaration(old_time)

    def test_function_list_marks_superseded(self):
        functions = _functions()
        old_time = _get(functions, "time", 51)
        old_time.full_definition = "pbl_time32_t time_time32(pbl_time32_t *tloc)"
        self.assertEqual(
            function_list_entry(old_time),
            {
                "name": "time",
                "impl": "time_time32",
                "supersededRevision": 112,
                "declaration": "pbl_time32_t time_time32(pbl_time32_t *tloc)",
            },
        )
        self.assertEqual(
            function_list_entry(_get(functions, "time", 112)),
            {"name": "time__rev112", "impl": "time_impl"},
        )

    def test_internal_build(self):
        self.assertEqual(_table(_functions(internal=True)), _table(_functions()))
        self.assertEqual(
            _declared(_functions(internal=True)), ["glance", "other", "time"]
        )

    def test_frozen_platform_keeps_old_entry(self):
        functions = _functions(frozen_revision=89)
        self.assertEqual(_declared(functions), ["glance", "other", "time"])
        self.assertEqual(
            _table(functions),
            [("time", "time_time32"), ("other", "other"), ("glance", "glance_time32")],
        )
        old_time = _get(functions, "time", 51)
        # Declared and documented like the replacement, under its own symbol.
        self.assertEqual(old_time.declared_as, "time_impl")
        self.assertIsNone(old_time.superseded_revision)

    def test_frozen_before_both_keeps_one_stub(self):
        functions = _functions(frozen_revision=81)
        stubs = [
            f
            for f in functions
            if isinstance(f, exports.StubbedFunctionExport) and not f.skip_definition
        ]
        self.assertEqual([(f.name, f.added_revision) for f in stubs], [("glance", 83)])
        self.assertEqual(_declared(functions), ["glance", "other", "time"])

    def test_replacement_after_current_revision(self):
        functions = _parse(dict(EXPORTS, revision="111"))
        self.assertEqual(_declared(functions), ["glance", "other", "time"])
        self.assertEqual(
            _table(functions),
            [("time", "time_time32"), ("other", "other"), ("glance", "glance_time32")],
        )
        # Declared like the replacement it does not have yet.
        self.assertEqual(_get(functions, "time", 51).declared_as, "time_impl")

    def test_superseded_twice(self):
        definitions = _with(
            130,
            {
                "type": "function",
                "name": "time",
                "implName": "time_a",
                "addedRevision": "51",
                "supersededRevision": "112",
            },
            {
                "type": "function",
                "name": "time",
                "implName": "time_b",
                "addedRevision": "112",
                "supersededRevision": "130",
            },
            {
                "type": "function",
                "name": "time",
                "implName": "time_c",
                "addedRevision": "130",
            },
        )
        functions = _parse(definitions)
        self.assertEqual(
            _table(functions),
            [
                ("time", "time_a"),
                ("time__rev112", "time_b"),
                ("time__rev130", "time_c"),
            ],
        )
        self.assertEqual(_declared(functions), ["time"])
        self.assertFalse(_get(functions, "time", 130).deprecated)

        between = _parse(definitions, frozen_revision=120)
        self.assertEqual(
            _table(between), [("time", "time_a"), ("time__rev112", "time_b")]
        )
        kept = [f for f in between if f.name == "time" and not f.deprecated]
        kept = [f for f in kept if not f.skip_definition]
        self.assertEqual(
            [(f.added_revision, f.declared_as) for f in kept], [(112, "time_c")]
        )

        before = _parse(definitions, frozen_revision=89)
        self.assertEqual(_table(before), [("time", "time_a")])
        # Declared like the newest one, as on current platforms.
        self.assertEqual(_get(before, "time", 51).declared_as, "time_c")


OLD = {
    "type": "function",
    "name": "time",
    "implName": "time_time32",
    "addedRevision": "51",
    "supersededRevision": "112",
}
NEW = {"type": "function", "name": "time", "addedRevision": "112"}


class TestSupersedeErrors(unittest.TestCase):
    def assertRejected(self, *entries, revision=112):
        with self.assertRaises(RuntimeError):
            _parse(_with(revision, *entries))

    def test_missing_replacement(self):
        self.assertRejected(OLD)

    def test_replacement_at_another_revision(self):
        self.assertRejected(OLD, dict(NEW, addedRevision="113"), revision=113)

    def test_superseded_replacement_missing(self):
        self.assertRejected(OLD, dict(NEW, supersededRevision="120"), revision=120)

    def test_duplicate_without_superseding(self):
        self.assertRejected(
            {"type": "function", "name": "time", "addedRevision": "51"}, NEW
        )

    def test_deprecated_superseded(self):
        self.assertRejected(dict(OLD, deprecated=True), NEW)

    def test_internal_superseded(self):
        old = {k: v for k, v in OLD.items() if k != "addedRevision"}
        self.assertRejected(dict(old, internal=True), NEW)

    def test_superseded_type(self):
        self.assertRejected(
            {"type": "type", "name": "Foo", "supersededRevision": "112"}
        )

    def test_superseded_define(self):
        self.assertRejected(
            {"type": "define", "name": "FOO", "supersededRevision": "112"}
        )


if __name__ == "__main__":
    unittest.main()
