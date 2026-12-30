# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0

import io
import os
import re

import exports
from doc_comments import to_bang_comments


def writeline(f, line=""):
    f.write(line + "\n")


def strip_internal_comments(comment_string):
    """Takes a multiline comment string and strips out the parts of the comment after an @internal keyword"""
    if "@internal" in comment_string:
        comment_string = to_bang_comments(comment_string)
    result = []
    for line in comment_string.splitlines():
        if "@internal" in line:
            # Skip the rest
            break
        result.append(line)
    return "\n".join(result)


def strip_internal_subcomments(string):
    """Takes a multiline comment string and strips out the parts of the comment after an @internal keyword"""
    if "@internal" in string:
        string = to_bang_comments(string)
    result = []
    in_internal_comment = False
    for line in string.splitlines():
        if "@internal" in line and line.lstrip().startswith("//!"):
            in_internal_comment = True
        elif in_internal_comment:
            if not line.lstrip().startswith("//!"):
                in_internal_comment = False
                result.append(line)
        else:
            result.append(line)
    return "\n".join(result)


# On a platform frozen with a 32-bit time_t, how the time types of a superseded
# function are spelled where it is declared like its replacement.
TIME32_SPELLINGS = re.compile(r"\bpbl_time32_t\b|\b([A-Z]\w*)32\b")


def _normalised_declaration(declaration, symbol, name):
    """A declaration under the name, with 32-bit time types spelled like those
    of the frozen platform's apps and whitespace made uniform."""
    declaration = re.sub(rf"\b{re.escape(symbol)}\b", name, declaration, count=1)
    declaration = TIME32_SPELLINGS.sub(lambda m: m.group(1) or "time_t", declaration)
    return " ".join(re.sub(r"([(),*\[\]])", r" \1 ", declaration).split())


def rename_full_definition(e):
    if getattr(e, "declared_definition", None):
        # Only the width of time_t may tell the two apart, which the platform fixes.
        own = _normalised_declaration(e.full_definition, e.impl_name, e.name)
        declared = _normalised_declaration(e.declared_definition, e.declared_as, e.name)
        if own != declared:
            raise RuntimeError(
                f"{e.name}: declared like its replacement, {declared!r}, "
                f"but its own declaration is {own!r}"
            )
        return e.declared_definition.replace(e.declared_as, e.name, 1)
    if hasattr(e, "impl_name"):
        return e.full_definition.replace(e.impl_name, e.name, 1)
    else:
        return e.full_definition


def function_declaration(e):
    """The declaration of a function. One whose shim symbol is not its name binds the name to it,
    so objects built against an older SDK keep the symbol, and slot, they were built for."""
    declaration = rename_full_definition(e).strip()
    if e.symbol == e.name:
        return declaration + ";"
    # The asm label goes right after the parameter list. Anything there, such as an attribute
    # spelled with a compiler.h macro, would end up before it.
    if _after_parameters(declaration, e.name):
        raise RuntimeError(
            f"{e.name}: cannot bind a declaration with something after its "
            f"parameters to {e.symbol}"
        )
    return f'{declaration} __asm__("{e.symbol}");'


def _after_parameters(declaration, name):
    """What a function declaration has after its parameter list."""
    m = re.search(rf"\b{re.escape(name)}\s*\(", declaration)
    if m is None:
        raise RuntimeError(f"{name}: not declared as a function: {declaration!r}")
    depth = 0
    for i in range(m.end() - 1, len(declaration)):
        if declaration[i] == "(":
            depth += 1
        elif declaration[i] == ")":
            depth -= 1
            if depth == 0:
                return declaration[i + 1 :].strip()
    raise RuntimeError(f"{name}: unbalanced parameter list: {declaration!r}")


def collect_type_renames(exports_tree, shared):
    # The firmware's explicit 32-bit time is the time_t of a frozen platform's apps, but not of
    # the shared header's.
    renames = {"pbl_time32_t": "int32_t" if shared else "time_t"}

    def collect(e):
        if e.type in ("type", "define") and e.impl_name != e.name:
            renames[e.impl_name] = e.name

    exports.walk_tree(exports_tree, collect)
    return renames


def apply_renames(text, renames):
    if not renames:
        return text
    pattern = re.compile(r"\b(" + "|".join(map(re.escape, renames)) + r")\b")
    return pattern.sub(lambda m: renames[m.group(1)], text)


SELECTED_DEFINE_RE = re.compile(r"#define (\w+)\((\w+), (\w+)\)\s+\((\w+)\)")


def selected_argument(e):
    """Of a define that picks one of its two arguments, the names of both
    and whether the first is the one picked."""
    m = SELECTED_DEFINE_RE.fullmatch(e.full_definition.strip())
    if not m or m.group(4) not in m.group(2, 3):
        raise RuntimeError(
            f"{e.name}: a define with selectedBy takes two arguments and is one of them"
        )
    return m.group(2), m.group(3), m.group(4) == m.group(2)


CONDITION_RE = re.compile(r"#(?:if|elif) defined\(\w+\)(?: \|\| defined\(\w+\))*")


def active_lines(lines, defined):
    """The lines of a one-level #if defined() chain a set of defines leaves.
    A condition is one define, or several joined by ||."""
    active = []
    taken = False
    current = False
    for line in lines:
        if CONDITION_RE.fullmatch(line):
            names = re.findall(r"defined\((\w+)\)", line)
            current = not taken and any(name in defined for name in names)
        elif line == "#else":
            current = not taken
        elif line == "#endif":
            current = False
        elif line.startswith(("#if", "#elif")):
            raise RuntimeError(
                f"sdkDefinition: only '#if defined(X) || defined(Y)' chains: {line}"
            )
        elif current:
            active.append(line)
        taken = taken or current
    return active


def define_text(e, shared):
    """A define as the SDK header states it. The firmware's own definition
    is the one of its platform. A header shared by every platform of an ABI
    has what depends on the platform go by the defines of the app build."""
    if not shared:
        return e.full_definition
    if e.sdk_definition is not None:
        return "\n".join(e.sdk_definition)
    if e.selected_by is not None:
        first, second, _ = selected_argument(e)
        signature = f"#define {e.name}({first}, {second})"
        # A flexible binary runs on watches with and without a feature it
        # does not require, and asks the watch.
        runtime = ""
        if e.runtime_feature is not None:
            runtime = (
                "#elif defined(PBL_FLEXIBLE)\n"
                f"{signature} \\\n"
                f"  (platform_has_feature({e.runtime_feature}) ? ({first}) : ({second}))\n"
            )
        if e.runtime_call is not None:
            # A binary built for neither of two kinds of watch asks which
            # one it is on.
            return (
                f"#if defined({e.selected_by})\n"
                f"{signature} ({first})\n"
                f"#elif defined({e.rejected_by})\n"
                f"{signature} ({second})\n"
                "#else\n"
                f"{signature} \\\n"
                f"  ({e.runtime_call} ? ({first}) : ({second}))\n"
                "#endif"
            )
        return (
            f"#if defined({e.selected_by})\n"
            f"{signature} ({first})\n"
            f"{runtime}"
            "#else\n"
            f"{signature} ({second})\n"
            "#endif"
        )
    return e.full_definition


# Without the defines of the platform a shared header would quietly be that
# of a platform that has nothing. Only a flexible binary is built for both
# shapes or colour depths.
PLATFORM_DEFINES_CHECK = """\
#if (defined(PBL_COLOR) + defined(PBL_BW) + defined(PBL_ANY_COLOR)) != 1 || \\
    (defined(PBL_RECT) + defined(PBL_ROUND) + defined(PBL_ANY_SHAPE)) != 1 || \\
    ((defined(PBL_ANY_SHAPE) || defined(PBL_ANY_COLOR)) && !defined(PBL_FLEXIBLE))
#error "Build with the defines of the platform, see its platform.json"
#endif
"""


# A binary built for both shapes or both colour depths is given the define of
# neither, so code that goes by one in the preprocessor is that of no
# display: it compiles, and draws for the wrong one. The compiler refuses
# the define from here on, and shows this line with what to do instead.
ANY_DEFINES_REFUSED = """\
#if defined(PBL_ANY_SHAPE)
#pragma GCC poison PBL_ROUND PBL_RECT  // One binary for both shapes: use {round}platform_display_is_round(), or narrow targetPlatforms down to "rect" or "round"
#endif
#if defined(PBL_ANY_COLOR)
#pragma GCC poison PBL_COLOR PBL_BW  // One binary for both colour depths: use {color}platform_display_is_color(), or narrow targetPlatforms down to "color" or "bw"
#endif
"""


def any_defines_refused(header_type):
    """The end of a shared header. A worker has the calls, not the macros
    of the graphics group."""
    app = header_type == "app"
    return ANY_DEFINES_REFUSED.format(
        round="PBL_IF_ROUND_ELSE() or " if app else "",
        color="PBL_IF_COLOR_ELSE(), COLOR_FALLBACK() or " if app else "",
    )


def make_app_header(
    exports_tree, output_filename, header_type, inject_text, shared=True
):
    output_filename_dir = os.path.dirname(output_filename)
    if not os.path.exists(output_filename_dir):
        os.makedirs(output_filename_dir)

    """ header_type can be either "app", "worker" or "both" """
    with io.StringIO() as f:
        writeline(f, "#pragma once")
        writeline(f)
        if shared:
            f.write(PLATFORM_DEFINES_CHECK)
            writeline(f)
        if inject_text is not None:
            f.write(inject_text)
            writeline(f)
        writeline(f, "#include <locale.h>")
        writeline(f, "#include <stdlib.h>")
        writeline(f, "#include <stdint.h>")
        writeline(f, "#include <stdio.h>")
        writeline(f, "#include <stdbool.h>")
        writeline(f, "#include <string.h>")
        writeline(f, "#include <time.h>")
        if shared:
            # The SDK build defines time_t, and hides the C library's <time.h>. Other builds
            # get it from the C library.
            writeline(f, "#include <sys/types.h>")
        writeline(f)
        # The firmware ABI of the platform fixes the width of time_t. Fail the app build, also as
        # C99, if it has another one, such as the C library's.
        time_t_size = 8 if shared else 4
        writeline(f, "//! @internal")
        writeline(
            f,
            f"typedef char pbl_time_t_size_check_{header_type}"
            f"[(sizeof(time_t) == {time_t_size}) ? 1 : -1];",
        )
        writeline(f)
        writeline(f, '#include "pebble_warn_unsupported_functions.h"')
        if header_type == "app":
            writeline(f, '#include "pebble_sdk_version.h"')
        else:
            writeline(f, '#include "pebble_worker_sdk_version.h"')
        writeline(f)
        writeline(f, "#ifndef __FILE_NAME__")
        writeline(f, "#define __FILE_NAME__ __FILE__")
        writeline(f, "#endif")
        writeline(f)

        def format_export(e):
            skip = (
                (header_type == "app" and e.worker_only)
                or (header_type == "worker" and e.app_only)
                or (header_type == "worker_only" and not e.worker_only)
                or e.deprecated
            )
            if isinstance(e, exports.Group):
                if not skip:
                    line = f"//! @addtogroup {e.name}"
                    if e.display_name is not None:
                        line += f" {e.display_name}"
                    writeline(f, line)

                    if e.comment is not None:
                        writeline(f, strip_internal_comments(e.comment))

                    writeline(f, "//! @{")
                    writeline(f)
                format_export_list(e.exports)
                if not skip:
                    writeline(f, f"//! @}} // group {e.name}")
                    writeline(f)
                return
            elif e.type == "forward_struct":
                if skip:
                    return
                writeline(f, "struct " + e.name + ";")
                writeline(f, "typedef struct " + e.name + " " + e.name + ";")
                writeline(f)
            elif isinstance(e, exports.StubbedFunctionExport):
                if skip:
                    return
                if not e.removed and not e.skip_definition and not e.deprecated:
                    if e.stub_definition is not None:
                        writeline(f, e.stub_definition)
                    elif e.stub_return == "void":
                        writeline(f, f"#define {e.name}(...) do {{}} while(0)")
                    else:
                        writeline(f, f"#define {e.name}(...) ({e.stub_return})")
                    writeline(f)
            elif e.type == "function":
                if skip:
                    return
                if not e.removed and not e.skip_definition and not e.deprecated:
                    if e.comment is not None:
                        writeline(f, strip_internal_comments(e.comment))
                    writeline(f, function_declaration(e))
                    writeline(f)
            elif e.type == "define":
                if skip:
                    return
                if e.comment is not None:
                    writeline(f, strip_internal_comments(e.comment))
                writeline(f, define_text(e, shared))
                writeline(f)
            elif e.type == "type":
                if skip:
                    return
                if e.comment is not None:
                    writeline(f, strip_internal_comments(e.comment))
                writeline(f, strip_internal_subcomments(e.full_definition + ";"))
                writeline(f)
            else:
                raise RuntimeError("Unknown type: %s", e.type)

            if not skip and e.include_after:
                for header in e.include_after:
                    writeline(f, f'#include "{header}"')
                writeline(f, "")  # space out these headers nicely.

        def format_export_list(export_list):
            for e in export_list:
                format_export(e)

        format_export_list(exports_tree)
        if shared:
            f.write(any_defines_refused(header_type))

        with open(output_filename, "w") as out:
            out.write(
                apply_renames(f.getvalue(), collect_type_renames(exports_tree, shared))
            )


import unittest


class TestStripInternalComments(unittest.TestCase):
    def test_non_internal(self):
        comment = "//! This is a comment\n//! It looks normal"
        self.assertEqual(strip_internal_comments(comment), comment)  # unchanged

    def test_internal_line(self):
        comment = "//! This is a comment\n//! @internal This is internal"
        self.assertEqual(strip_internal_comments(comment), "//! This is a comment")

    def test_internal_block(self):
        comment = (
            "//! This is a comment\n//! @internal This is internal//! More internal"
        )
        self.assertEqual(strip_internal_comments(comment), "//! This is a comment")

    def test_all_internal(self):
        comment = "//! @internal This is internal\n//! More internal"
        self.assertEqual(strip_internal_comments(comment), "")

    def test_trailing_newline_non_internal(self):
        comment = "//! This is a comment\n//! It looks normal\n"
        self.assertEqual(
            strip_internal_comments(comment),
            "//! This is a comment\n//! It looks normal",
        )

    def test_trailing_newline_internal_block(self):
        comment = (
            "//! This is a comment\n//! @internal This is internal//! More internal"
        )
        self.assertEqual(strip_internal_comments(comment), "//! This is a comment")


if __name__ == "__main__":
    unittest.main()
