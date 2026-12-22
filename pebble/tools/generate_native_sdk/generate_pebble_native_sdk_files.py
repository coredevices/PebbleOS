#!/usr/bin/env python
# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0



"""The native SDK of an ABI, from pebble/sdk: its headers, as they are, and
the two sides of the jump table in exports.tbl, libpebble.a, which apps
link, and pebble.auto.c, which the firmware builds."""

import argparse
import os
import re
import shutil
import subprocess
import sys
import tempfile
from os import path

sys.path.insert(0, path.dirname(path.abspath(__file__)))
sys.path.insert(0, path.join(path.dirname(path.abspath(__file__)), "..", "..", "..", "tools"))
sys.path.insert(0, path.join(path.dirname(path.abspath(__file__)), ".."))

from cross_compile import tool
from exports_table import read_table
from generate_app_sdk_version_header import generate_app_sdk_version_header
from generate_app_shim import make_app_shim_lib
from generate_fw_shim import make_fw_shims
from generate_json_api_description import make_json_api_description
from pebble_sdk_platform import pebble_platforms

INCLUDE_DIR = "include"
LIB_DIR = "lib"

# Who sees a function, by the header that declares it.
HEADER_ABIS = (
    ("pebble.h", ("common", "app")),
    ("pebble_worker.h", ("common", "worker")),
)

COMPILER_INCLUDE_RE = re.compile(
    r'^#include [<"]pbl/kernel/compiler\.h[>"]\n', re.MULTILINE
)


def _compiler_macros(pbl_root_dir):
    """Map each pbl/kernel/compiler.h macro to its GCC spelling.

    Only macros that are plain aliases are supported: an object-like macro
    becomes its definition, a function-like one is renamed to the builtin it
    forwards its arguments to.
    """
    include_dir = path.join(pbl_root_dir, "include", "pbl", "kernel")
    with open(path.join(include_dir, "compiler.h")) as f:
        frontend = f.read()
    with open(path.join(include_dir, "compiler", "gcc.h")) as f:
        backend = f.read()

    impls = {}
    for m in re.finditer(
        r"^#define (\w+_IMPL)(\(([^)]*)\))?[ \t]+(.+)$", backend, re.MULTILINE
    ):
        impls[m.group(1)] = (m.group(3), m.group(4).strip())

    macros = {}
    for m in re.finditer(
        r"^#define (PBL_\w+)(\(([^)]*)\))? (PBL_\w+_IMPL)\b", frontend, re.MULTILINE
    ):
        name, params, impl = m.group(1), m.group(3), m.group(4)
        impl_params, body = impls[impl]
        if params is None:
            macros[name] = body
            continue
        call = re.fullmatch(r"(\w+)\((.*)\)", body)
        args = [a.strip() for a in (impl_params or "").split(",")]
        if call and [a.strip() for a in call.group(2).split(",")] == args:
            macros[name] = call.group(1)
        else:
            macros[name] = None
    return macros


def expand_compiler_macros(pbl_root_dir, sdk_include_dir):
    """Rewrite the compiler.h macros SDK headers use into GCC spellings.

    Exported declarations are copied verbatim from the firmware, which builds
    with a newer C standard than apps do, so the SDK does not ship
    pbl/kernel/compiler.h.
    """
    # SDKs generated before this shipped the headers themselves.
    shutil.rmtree(path.join(sdk_include_dir, "pbl"), ignore_errors=True)

    macros = _compiler_macros(pbl_root_dir)
    token_re = re.compile(
        r"\b(" + "|".join(sorted(macros, key=len, reverse=True)) + r")\b"
    )

    def replace(m):
        expansion = macros[m.group(1)]
        if expansion is None:
            raise RuntimeError(f"{m.group(1)} cannot be expanded for the SDK")
        return expansion

    for root, _, files in os.walk(sdk_include_dir):
        for name in files:
            if not name.endswith(".h"):
                continue
            header = path.join(root, name)
            with open(header) as f:
                text = f.read()
            new = token_re.sub(replace, COMPILER_INCLUDE_RE.sub("", text))
            if new != text:
                with open(header, "w") as f:
                    f.write(new)


def copy_headers(pbl_root_dir, sdk_include_dir):
    """The SDK headers, and the firmware headers the SDK ships as they are."""
    shutil.copytree(
        path.join(pbl_root_dir, "pebble", "sdk", "include"), sdk_include_dir, dirs_exist_ok=True
    )
    for src in (
        ("pebble", "include", "pebble", "process_management", "pebble_process_info.h"),
        ("pebble", "include", "pebble", "graphics", "draw", "gcolor_definitions.h"),
        ("pebble", "apps", "common", "applib", "pebble_warn_unsupported_functions.h"),
        # Apps that use the FFI bindings include it directly. Every platform of
        # the ABI has it, whether or not this one has Moddable.
        ("third_party", "moddable", "moddable", "xs", "includes", "xsffi.h"),
    ):
        shutil.copy(path.join(pbl_root_dir, *src), sdk_include_dir)
    expand_compiler_macros(pbl_root_dir, sdk_include_dir)


AUX_INFO_RE = re.compile(r"^/\* (.+?):\d+:\w+ \*/ .*?\b(\w+) \(", re.MULTILINE)
SLOT_RE = re.compile(r"^pbl_slot_(\w+):\s*\.word\s+(\S+)$", re.MULTILINE)


def compile_header(sdk_include_dir, header, defines, body, flags):
    """Compile a source that includes header and then has body, as an app build does. Returns the
    output of the compiler, as named by flags with an {out} placeholder."""
    with tempfile.TemporaryDirectory() as tmp:
        # What an app build generates.
        os.makedirs(path.join(tmp, "src"))
        for name in ("message_keys.auto.h", path.join("src", "resource_ids.auto.h")):
            open(path.join(tmp, name), "w").close()
        src = path.join(tmp, "sdk.c")
        with open(src, "w") as f:
            f.write(f'#include "{header}"\n{body}')
        out = path.join(tmp, "out")
        subprocess.run(
            [
                tool("gcc"),
                "-mcpu=cortex-m3",
                "-mthumb",
                "-std=c11",
                # As apps build: the SDK has its own struct tm, and time_t the width of the
                # firmware's.
                "-D_TIME_H_",
                "-D_TIME_T_DECLARED",
                "-D__time_t_defined",
                "-Dtime_t=__INT64_TYPE__",
                *[f"-D{d}" for d in defines],
                f"-I{sdk_include_dir}",
                f"-I{tmp}",
                *[flag.format(out=out, tmp=tmp) for flag in flags],
                src,
            ],
            check=True,
        )
        with open(out) as f:
            return f.read()


def declared_functions(sdk_include_dir, header, defines):
    """The functions the SDK's own headers declare to a build of header."""
    api_dir = path.join(path.realpath(sdk_include_dir), "pebble", "api") + os.sep
    text = compile_header(
        sdk_include_dir,
        header,
        defines,
        "",
        ["-aux-info", "{out}", "-c", "-o", path.join("{tmp}", "sdk.o")],
    )
    return {
        name for file, name in AUX_INFO_RE.findall(text) if path.realpath(file).startswith(api_dir)
    }


def bound_symbols(sdk_include_dir, header, defines, names):
    """The symbol each of the functions is bound to by its declaration in a build of header."""
    body = "".join(f"void *const pbl_slot_{n} = (void *)&{n};\n" for n in names)
    asm = compile_header(sdk_include_dir, header, defines, body, ["-S", "-o", "{out}"])
    return dict(SLOT_RE.findall(asm))


def check_declarations(sdk_include_dir, slots, platform_name):
    """The headers declare the functions of the table, and no others, each bound to the symbol of
    its slot."""
    defines = pebble_platforms[platform_name]["DEFINES"]
    for header, abis in HEADER_ABIS:
        declared = declared_functions(sdk_include_dir, header, defines)
        symbols = {s.name: s.symbol for s in slots if s.abi in abis}
        expected = set(symbols)
        problems = [f"{n}: in the table, not in {header}" for n in sorted(expected - declared)]
        problems += [
            f"{n}: in {header}, not in the table as {' or '.join(abis)}"
            for n in sorted(declared - expected)
        ]
        if not problems:
            bound = bound_symbols(sdk_include_dir, header, defines, sorted(expected))
            problems = [
                f"{n}: {header} binds it to {bound.get(n)}, its slot is {symbols[n]}"
                for n in sorted(expected)
                if bound.get(n) != symbols[n]
            ]
        if problems:
            raise RuntimeError(
                "pebble/sdk/exports.tbl and the SDK headers disagree:\n  " + "\n  ".join(problems)
            )


def generate_native_sdk(pbl_root_dir, pbl_output_dir, sdk_include_dir, sdk_lib_dir, platform_name):
    if platform_name not in pebble_platforms:
        raise RuntimeError(f"Unsupported platform: {platform_name}")

    slots = read_table(path.join(pbl_root_dir, "pebble", "sdk", "exports.tbl"))

    # A frozen platform's headers are those it was frozen with, which the newer slots are not in.
    frozen = path.join(pbl_root_dir, "pebble", "sdk", "frozen", platform_name, "include")
    if path.isdir(frozen):
        shutil.copytree(frozen, sdk_include_dir, dirs_exist_ok=True)
    else:
        copy_headers(pbl_root_dir, sdk_include_dir)
        for header, abis in HEADER_ABIS:
            generate_app_sdk_version_header(
                path.join(sdk_include_dir, header.replace(".h", "_sdk_version.h")),
                (s for s in slots if s.abi in abis),
            )
        check_declarations(sdk_include_dir, slots, platform_name)

    make_app_shim_lib(slots, sdk_lib_dir)
    make_fw_shims(slots, pbl_output_dir)
    make_json_api_description(slots, pbl_output_dir)

    # A frozen platform's headers are those it was frozen with.
    frozen = path.join(pbl_root_dir, "pebble", "sdk", "frozen", platform_name, "include")
    if path.isdir(frozen):
        shutil.copytree(frozen, sdk_include_dir, dirs_exist_ok=True)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description="Generate the Pebble native SDK files")
    parser.add_argument(
        "--sdk-dir", dest="sdk_dir", help="root of the SDK dir", metavar="SDKDIR", required=True
    )
    parser.add_argument("root_dir")
    parser.add_argument("output_dir")
    parser.add_argument("platform_name")
    options = parser.parse_args()

    sdk_include_dir = path.join(path.abspath(options.sdk_dir), INCLUDE_DIR)
    sdk_lib_dir = path.join(path.abspath(options.sdk_dir), LIB_DIR)
    for d in (sdk_include_dir, sdk_lib_dir):
        os.makedirs(d, exist_ok=True)

    generate_native_sdk(
        path.normpath(path.abspath(options.root_dir)),
        path.normpath(path.abspath(options.output_dir)),
        sdk_include_dir,
        sdk_lib_dir,
        options.platform_name,
    )
