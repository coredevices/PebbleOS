# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0

"""The app's side of the calls into the firmware, libpebble.a: a trampoline
for each exported function, which jumps to the function the firmware's table
holds at the function's place. Each ABI has trampolines of its own.

The firmware build makes the library of its ABI. For another one:

    generate_app_shim.py --abi rv32imc --api build/pebble/pebble_api.json \\
        --output sdk/rv32imc/lib
"""

import argparse
import json
import os.path
import subprocess
import sys
import tempfile
from types import SimpleNamespace

_HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(_HERE, "..", "..", "..", "tools"))
sys.path.insert(0, os.path.join(_HERE, ".."))
from cross_compile import tool
from pebble_sdk_platform import ABI_BUILDS, ABIS, abi_prefix

SHIM_PREAMBLE = """
.syntax unified
.thumb

"""

# We generate one of these trampolines for each function we export. This is a stub function
# that pretty much just sets us up to call 'jump_to_pbl_function', defined in the SHIM_FOOTER
# string.
SHIM_TEMPLATE = """
.section ".text.%(function_name)s"
.align 2
.thumb_func
.global %(function_name)s
.type %(function_name)s STT_FUNC
%(function_name)s:
        push {r0, r1, r2, r3}  @ Stack the original parameters. Remember that the caller
                               @ thinks they're calling a C function, not this shim function.
                               @ We don't want to touch these.
        ldr r1, =%(offset)d    @ Load up the index into the jump table array
        b jump_to_pbl_function @ See below...
 """

# This section defines the second part of the trampoline function. We only jump to it from
# the functions we define in SHIM_TEMPLATE. The SHIM_TEMPLATE function jumps to us after
# setting up the offset in the jump table in r1.
SHIM_FOOTER = """
.section ".text"
.type jump_to_pbl_function function
jump_to_pbl_function:
        adr r3, pbl_table_addr
        ldr r0, [r3]           @ r0 now holds the base address of the jump table
        add r0, r0, r1         @ add the offset to address the function pointer to the exported function
        ldr r2, [r0]           @ r2 now holds the address of the exported function
        mov r12, r2            @ r12 aka intra-procedure scratch register. We're allowed to
                               @ muck with this and not restore it
        pop {r0, r1, r2, r3}   @ Restore the original parameters to the exported C function
        bx r12                 @ And finally jump! Don't use branch and link, we want to
                               @ return to the original call site, not this shim

@ This pbl_table_addr variable will get compiled into our app binary. As part of our build process
@ the address of this variable will get poked into the PebbleProcessInfo meta data struct. Then, when
@ we load the app from flash we change the value of the variable to point the jump table exported
@ by the OS.
.align
pbl_table_addr:
.long 0xA8A8A8A8

"""


# RV32: t1 and t2 are the caller's to lose, and hold no argument.
RISCV_PREAMBLE = ""

RISCV_TEMPLATE = """
.section ".text.%(function_name)s","ax",@progbits
.globl %(function_name)s
.type %(function_name)s, @function
%(function_name)s:
        li t2, %(offset)d      # The function's place in the table
        tail jump_to_pbl_function
"""

RISCV_FOOTER = """
.section ".text","ax",@progbits
.type jump_to_pbl_function, @function
jump_to_pbl_function:
1:      auipc t1, %pcrel_hi(pbl_table_addr)
        lw t1, %pcrel_lo(1b)(t1)   # The table, wherever the app was loaded
        add t1, t1, t2
        lw t1, 0(t1)
        jr t1                  # The function returns to the app

# The firmware writes the address of its table here when it loads the app.
.balign 4
.globl pbl_table_addr
pbl_table_addr:
.long 0xA8A8A8A8
"""

SHIMS = {
    "armv7m": (SHIM_PREAMBLE, SHIM_TEMPLATE, SHIM_FOOTER),
    "rv32imc": (RISCV_PREAMBLE, RISCV_TEMPLATE, RISCV_FOOTER),
}


def gen_shim_asm(functions, abi=ABIS[0]):
    preamble, template, footer = SHIMS[abi]
    output = []

    output.append(preamble)
    for idx, fun in enumerate(functions):
        if not fun.removed:
            output.append(template % {"function_name": fun.symbol, "offset": idx * 4})
    output.append(footer)

    return "\n".join(output)


ENTRY_SRC = os.path.join(
    os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))),
    "sdk",
    "libpebble",
    "entry.c",
)
ENTRY_CFLAGS = [
    "-std=c11",
    "-Os",
    "-ffunction-sections",
    "-fdata-sections",
    "-Wall",
    "-Werror",
]


class CompilationFailedError(Exception):
    pass


def _compile(src, obj, flags):
    gcc_process = subprocess.Popen(
        [
            tool("gcc"),
            *flags,
            "-c",
            "-o",
            obj,
            src,
        ],
        stdout=subprocess.PIPE,
        stderr=subprocess.PIPE,
    )
    output = gcc_process.communicate()
    if gcc_process.returncode != 0:
        print(output[1])
        raise CompilationFailedError()


def build_shim(shim_s, dest_dir, abi=ABIS[0]):
    shim_a = os.path.join(dest_dir, "libpebble.a")
    # Delete any existing archive, otherwise `ar` will append/insert to it:
    if os.path.exists(shim_a):
        os.remove(shim_a)

    with tempfile.TemporaryDirectory() as obj_dir:
        objs = [os.path.join(obj_dir, "pebble.o"), os.path.join(obj_dir, "entry.o")]
        flags = ABI_BUILDS[abi]["flags"]
        pic = ["-fPIC"] if "-fPIE" in flags else []
        _compile(shim_s, objs[0], [f for f in flags if f != "-fPIE"] + pic)
        _compile(ENTRY_SRC, objs[1], [*flags, *ENTRY_CFLAGS])

        ar_process = subprocess.Popen(
            # D: no timestamps or owners, the library is the same wherever
            # and whenever it is built.
            [tool("ar"), "rcsD", shim_a, *objs],
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
        )
        output = ar_process.communicate()
        if ar_process.returncode != 0:
            print(output[1])
            raise CompilationFailedError()


def make_app_shim_lib(functions, sdk_lib_dir, abi=ABIS[0]):
    temp_asm_fd, temp_asm_file = tempfile.mkstemp(suffix="pbl_shim.s")
    os.close(temp_asm_fd)
    try:
        with open(temp_asm_file, "w") as shim_s:
            shim_s.write(gen_shim_asm(functions, abi))

        build_shim(temp_asm_file, sdk_lib_dir, abi)
    finally:
        os.remove(temp_asm_file)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--abi", required=True, choices=ABIS)
    parser.add_argument(
        "--api", required=True, help="pebble_api.json of a firmware build"
    )
    parser.add_argument(
        "--cross-compile", help="prefix of the ABI's toolchain (default: on PATH)"
    )
    parser.add_argument("--output", required=True, help="directory for libpebble.a")
    args = parser.parse_args()

    os.environ["CROSS_COMPILE"] = (
        args.cross_compile
        or abi_prefix(args.abi)
        or ABI_BUILDS[args.abi]["prefixes"][0]
    )
    with open(args.api) as f:
        functions = [
            # The names of the description are the symbols already.
            SimpleNamespace(symbol=f["name"], removed=f["removed"])
            for f in json.load(f)["functions"]
        ]
    os.makedirs(args.output, exist_ok=True)
    try:
        make_app_shim_lib(functions, args.output, args.abi)
    except CompilationFailedError:
        sys.exit(f"error: could not build libpebble.a for {args.abi}")


if __name__ == "__main__":
    main()
