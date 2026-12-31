# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""A flexible project built for another ABI: what is in its bundle, what
its binary says, and that the binary runs when the firmware's loader has
loaded it."""

import json
import re
import shutil
import struct
import subprocess
import zipfile

import pytest

ABI = "rv32imc"
BINARY = f"any.{ABI}"

# Where rv32run loads an app, and what a call returns unless told otherwise
APP_BASE = 0x20000000
SCRATCH = 0x60000000

# PebbleProcessInfo and the PebblePlatformInfo after the build ID
LOAD_SIZE, ENTRY, TABLE_SLOT, RELOC_COUNT, VIRTUAL_SIZE = 0x0E, 0x10, 0x5C, 0x64, 0x80
LOAD_SIZE_HI, VIRTUAL_SIZE_HI, HEADER_SIZE = 0x82, 0x83, 0x84
PLATFORM_INFO_ABI = 0xAA
ABI_ARMV7M, ABI_UNASSIGNED = 1, 0xFF
TABLE_PLACEHOLDER = 0xA8A8A8A8


class Binary:
    def __init__(self, data):
        self.data = data
        (load,) = struct.unpack_from("<H", data, LOAD_SIZE)
        (virtual,) = struct.unpack_from("<H", data, VIRTUAL_SIZE)
        self.load_size = load | data[LOAD_SIZE_HI] << 16
        self.virtual_size = virtual | data[VIRTUAL_SIZE_HI] << 16
        (self.entry,) = struct.unpack_from("<L", data, ENTRY)
        (self.table_slot,) = struct.unpack_from("<L", data, TABLE_SLOT)
        (count,) = struct.unpack_from("<L", data, RELOC_COUNT)
        self.relocations = struct.unpack_from(f"<{count}L", data, self.load_size)
        self.abi = data[PLATFORM_INFO_ABI]

    def check(self):
        """What the loader and the firmware check before they run it."""
        data = self.data
        assert data[:6] == b"PBLAPP"
        assert len(data) == self.load_size + 4 * len(self.relocations)
        assert self.load_size <= self.virtual_size
        assert HEADER_SIZE <= self.entry < self.load_size
        assert self.entry % 2 == 0
        assert self.table_slot % 4 == 0
        assert HEADER_SIZE <= self.table_slot <= self.load_size - 4
        assert struct.unpack_from("<L", data, self.table_slot) == (TABLE_PLACEHOLDER,)
        for offset in self.relocations:
            # A word of the image, that holds an address in it
            assert HEADER_SIZE <= offset <= self.load_size - 4
            (value,) = struct.unpack_from("<L", data, offset)
            assert value <= self.virtual_size


class Call:
    def __init__(self, name, args):
        self.name = name
        self.args = args
        self.memory = {}

    def string(self, arg):
        return self.memory[arg].split(b"\0")[0].decode()


def run(rv32run, functions, binary, returns=None):
    """The calls an app makes into the firmware, and what it exits with."""
    args = [f"{functions.index(n)}={v}" for n, v in (returns or {}).items()]
    result = subprocess.run(
        [rv32run, binary, *args],
        check=False,
        stdout=subprocess.PIPE,
        text=True,
        timeout=60,
    )
    calls = []
    status = None
    for line in result.stdout.splitlines():
        kind, *words = line.split()
        if kind == "call":
            index, *registers = words
            calls.append(Call(functions[int(index)], [int(r, 16) for r in registers]))
        elif kind == "mem":
            calls[-1].memory[int(words[0])] = bytes.fromhex(words[1])
        elif kind == "exit":
            status = int(words[0], 16)
        else:
            pytest.fail(f"{binary} does not run: {line}")
    assert result.returncode == 0 and status is not None, result.stdout
    return calls, status


def read(path):
    with open(path, "rb") as f:
        return f.read()


@pytest.fixture(scope="module")
def app(build):
    return build.run("app")[0]


def test_bundle_has_a_binary_for_each_abi(app):
    with zipfile.ZipFile(app / "app.pbb") as bundle:
        names = set(bundle.namelist())
        index = json.loads(bundle.read("bundle.json"))
        binaries = {b["directory"]: b for b in index["binaries"]}
        assert set(binaries) == {"any", BINARY}
        first, other = binaries["any"], binaries[BINARY]
        assert first["platform"]["abi"] == "armv7m"
        assert other["platform"]["abi"] == ABI
        assert other["platform"]["flexible"]
        # The same binary but for what it is compiled for
        for key in ("display", "requires", "limits"):
            assert other["platform"][key] == first["platform"][key]

        # One set of resources, which the binary of the other ABI points at
        assert "resourcesDirectory" not in first
        assert other["resourcesDirectory"] == "any"
        assert other["resources"] == first["resources"]
        assert f"any/{first['resources']}" in names
        assert {n for n in names if n.startswith(BINARY + "/")} == {
            f"{BINARY}/pebble-app.bin",
            f"{BINARY}/manifest.json",
        }
        manifest = json.loads(bundle.read(f"{BINARY}/manifest.json"))
        assert manifest["application"]["size"] == len(
            bundle.read(f"{BINARY}/pebble-app.bin")
        )

        # What is in the bundle is what was built
        assert bundle.read(f"{BINARY}/pebble-app.bin") == read(
            app / "abi" / ABI / BINARY / "pebble-app.bin"
        )


def test_binaries_say_their_abi_and_can_be_loaded(app):
    first = Binary(read(app / "any" / "pebble-app.bin"))
    other = Binary(read(app / "abi" / ABI / BINARY / "pebble-app.bin"))
    first.check()
    other.check()
    assert first.abi == ABI_ARMV7M
    # An experimental ABI has no number of its own
    assert other.abi == ABI_UNASSIGNED
    # The pointers to the names and to what they point at, at least
    assert len(other.relocations) >= 3


def test_app_runs(app, rv32run, functions):
    binary = app / "abi" / ABI / BINARY / "pebble-app.bin"
    now = 0x1122334455667788
    window = SCRATCH + 0x40
    layer = SCRATCH + 0x80
    calls, status = run(
        rv32run,
        functions,
        binary,
        {"time": now, "window_create": window, "window_get_root_layer": layer},
    )
    assert [c.name for c in calls] == [
        "time",
        "localtime",
        "window_create",
        "window_get_root_layer",
        "layer_set_update_proc",
        "window_stack_push",
        "tick_timer_service_subscribe",
        "app_log",
        "app_event_loop",
        "window_destroy",
    ]
    assert status == 0
    by_name = {c.name: c for c in calls}

    # A 64-bit time_t, returned in two registers and kept whole in the data
    assert by_name["time"].args[0] == 0
    assert by_name["localtime"].memory[0][:8] == struct.pack("<Q", now)

    # What a function returns reaches the next, with a value out of the data
    assert by_name["window_get_root_layer"].args[0] == window
    assert by_name["layer_set_update_proc"].args[0] == layer
    assert by_name["window_stack_push"].args[:2] == [window, 1]
    assert by_name["window_destroy"].args[0] == window

    # A function of the app, where the app was loaded
    image = Binary(read(binary))
    draw = by_name["layer_set_update_proc"].args[1]
    assert APP_BASE + 0x84 <= draw < APP_BASE + image.load_size
    units, handler = by_name["tick_timer_service_subscribe"].args[:2]
    assert units == 1 << 1  # MINUTE_UNIT
    assert APP_BASE + 0x84 <= handler < APP_BASE + image.load_size

    # Pointers in the data, moved to where the app was loaded
    log = by_name["app_log"]
    assert log.args[0] == 100 and log.args[2] == 3
    assert log.string(1) == "one"
    assert log.string(3) == "two"
    assert log.string(4) == "three"


@pytest.mark.parametrize(
    "instruction, runs",
    [
        (0x00008067, True),  # ret
        (0x8082, True),  # c.ret
        (0x00009067, False),  # jalr with a function it has none of
        (0x60051513, False),  # clz, of Zbb, where slli has a shift
        (0x40A57533, False),  # andn, of Zbb, where and has no alternative
        (0xC0002573, False),  # rdcycle: an app has no CSR
        (0x1502, False),  # c.slli by 32
        (0x8002, False),  # c.jr to nowhere
        (0x00000000, False),
    ],
)
def test_runner_takes_the_instructions_of_the_abi_alone(
    app, rv32run, tmp_path, instruction, runs
):
    """What runs the binaries here must not run what a core of the ABI
    would not: put one instruction where the app is entered."""
    image = bytearray(read(app / "abi" / ABI / BINARY / "pebble-app.bin"))
    size = 4 if instruction & 3 == 3 else 2
    entry = Binary(bytes(image)).entry
    # A return after it, for what does not fault and is not one itself
    image[entry : entry + size + 2] = instruction.to_bytes(size, "little") + b"\x82\x80"
    path = tmp_path / "app.bin"
    path.write_bytes(image)
    result = subprocess.run(
        [rv32run, path], check=False, stdout=subprocess.PIPE, text=True, timeout=60
    )
    assert (result.returncode == 0) == runs, result.stdout
    assert result.stdout.startswith("exit" if runs else "fault"), result.stdout


def test_worker_runs(build, rv32run, functions):
    # At a time of its own, or every build is a new one and builds it all
    at = "-DPEBBLE_TIMESTAMP=1700000000"
    out = build.run("worker", at)[0]
    with zipfile.ZipFile(out / "worker.pbb") as bundle:
        assert f"{BINARY}/pebble-worker.bin" in bundle.namelist()
    for binary, loop in (
        ("pebble-app.bin", "app_event_loop"),
        ("pebble-worker.bin", "worker_event_loop"),
    ):
        path = out / "abi" / ABI / BINARY / binary
        Binary(read(path)).check()
        calls, _ = run(rv32run, functions, path)
        assert [c.name for c in calls] == [loop]

    # A change to the worker of this ABI alone reaches the bundle
    worker = out / "abi" / ABI / BINARY / "pebble-worker.bin"
    before = read(worker)
    header = build.project("worker") / "src" / "c" / "riscv.h"
    header.write_text(header.read_text().replace("LOOPS 1", "LOOPS 2"))
    build.run("worker", at)
    assert read(worker) != before
    with zipfile.ZipFile(out / "worker.pbb") as bundle:
        assert bundle.read(f"{BINARY}/pebble-worker.bin") == read(worker)


def test_app_with_a_package_runs(build, rv32run, functions):
    build.run("package")
    source = build.project("package")
    with zipfile.ZipFile(source / "dist.zip") as dist:
        names = dist.namelist()
        assert "binaries/any/libfixture-package.a" in names
        assert f"binaries/{BINARY}/libfixture-package.a" in names

    # As `npm install` leaves a Pebble package
    installed = build.project("package_app") / "node_modules" / "fixture-package"
    installed.mkdir(parents=True)
    shutil.copy(source / "package.json", installed)
    shutil.copy(source / "dist.zip", installed)

    out = build.run("package_app")[0]
    path = out / "abi" / ABI / BINARY / "pebble-app.bin"
    Binary(read(path)).check()
    calls, _ = run(rv32run, functions, path)
    assert [(c.name, c.args[0]) for c in calls] == [("psleep", 42)]


# Built for the ABI alone, as what these are about is its toolchain.
ONLY = (f"-DPEBBLE_ABI={ABI}", "-DPEBBLE_ABIS=")


def test_compiler_library_runs(build, rv32run, functions):
    """With soft float, 64-bit division is a call into libgcc, which has to
    be position independent as the app is."""
    out = build.run("libgcc", *ONLY)[0]
    path = out / BINARY / "pebble-app.bin"
    Binary(read(path)).check()
    calls, _ = run(rv32run, functions, path)
    assert [(c.name, c.args[0]) for c in calls] == [("psleep", 1000000)]


def test_code_that_cannot_move_is_refused(build):
    """Code that was not compiled position independent only runs where it
    was linked. The build has to refuse it, never to let it run."""
    out, output = build.run("absolute", *ONLY, check=False)
    assert out is None
    assert "only runs where it was linked" in output, output


def test_configuration_reaches_the_other_abi(build, tmp_path):
    text = "@CMAKE_COMMAND@ ]==] ${CMAKE_COMMAND}"

    def cache(*args):
        out = build.run("app", *args)[0]
        with open(out / "abi" / ABI / "CMakeCache.txt") as f:
            return f.read()

    given = cache(
        "-DCMAKE_BUILD_TYPE=Debug",
        "-DCMAKE_C_STANDARD=11",
        f"-DCMAKE_PREFIX_PATH={tmp_path}",
        f"-DCMAKE_MODULE_PATH={tmp_path}",
        "-DCMAKE_C_FLAGS=-DFIXTURE_FEATURE=1",
        "-DFIXTURE_OPTION=7",
        f"-DFIXTURE_TEXT={text}",
        f"-DFIXTURE_DIR={tmp_path}",
        # A name the build has a variable of its own by
        "-Dbuild=fixture",
    )
    assert "CMAKE_BUILD_TYPE:STRING=Debug" in given
    assert "CMAKE_C_STANDARD:STRING=11" in given
    # Where the project is to look for what it uses
    assert f"CMAKE_PREFIX_PATH:STRING={tmp_path}" in given
    assert f"CMAKE_MODULE_PATH:STRING={tmp_path}" in given
    assert "CMAKE_C_FLAGS:STRING=-DFIXTURE_FEATURE=1" in given
    assert "FIXTURE_OPTION:STRING=7" in given
    # As it was given, whatever it would mean to CMake
    assert f"FIXTURE_TEXT:STRING={text}" in given
    # A path the project declares, which is not one the build found
    assert f"FIXTURE_DIR:PATH={tmp_path}" in given
    assert "build:STRING=fixture" in given
    # What the first build found is not given: the other finds its own
    assert (
        "FIXTURE_FOUND"
        not in (build.project("app") / "build/abi/cache.cmake").read_text()
    )
    assert "FIXTURE_FOUND:PATH=" in given
    # The first ABI's processor is what projects know it by
    out = build.project("app") / "build"
    system = next(out.glob("CMakeFiles/*/CMakeSystem.cmake")).read_text()
    assert 'set(CMAKE_SYSTEM_PROCESSOR "arm")' in system
    # The compiler is its own
    assert "riscv" in re.search(r"PEBBLE_GCC:\w+=(.*)", given)[1]

    # What is no longer set is no longer set there
    assert "FIXTURE_OPTION" not in cache("-UFIXTURE_OPTION")
