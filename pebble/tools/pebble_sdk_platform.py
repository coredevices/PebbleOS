# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The SDK platforms, as the builds know them.

A platform is a name and a description (see docs/sdk/platforms.md):

    {
        "version": 1,
        "name": "emery",
        "abi": "armv7m",
        "display": {"width": 200, "height": 228, "shape": "rect", "color": True},
        "features": ["microphone", "touch", ...],
        "limits": {"app_binary": 131072, "app_memory": 131072, ...},
        "moddable": True,
    }

`pebble_platforms` maps each known name to what the builds read: the
defines and resource tags derived from the description, and the limits.
The platforms come from

- the frozen platforms below, whose SDK no longer changes;
- Kconfig.platform, in a firmware checkout, which defines the platforms the
  firmware is built for;
- the `platform.json` of each platform of an SDK, when this is the SDK's
  copy.
"""

import json
import os
import re
import shutil

DESCRIPTOR_VERSION = 1

# What app binaries are compiled for, the first being that of every platform.
ABIS = ("armv7m", "rv32imc")

# The ABIs no watch runs yet. What a binary of one is compiled with may
# still change, so a project is only built for one it asks for.
EXPERIMENTAL_ABIS = ("rv32imc",)

# The number a binary and a watch say their ABI by. An ABI is given one when
# it is no longer experimental, and keeps it: until then its binaries say
# ABI_UNASSIGNED, which only firmware made to test it runs.
ABI_NUMBERS = {"armv7m": 1}
ABI_UNASSIGNED = 0xFF

# What a binary of each ABI is built with.
#
# toolchain: the directory of its compiler beside an installed SDK.
# prefixes: what the names of the compiler's tools start with, the first
#   one found being used: our own toolchain's ahead of the others'.
# flags: what all of it is compiled and linked with.
# firmware_flags: those of the flags a firmware that runs the binaries is
#   compiled with as well, or the two do not agree on a call or on the
#   layout of a structure. The firmware build checks that it has them.
# firmware_refused: what such a firmware must not be compiled with, where
#   the compiler does without a flag what the ABI needs.
# app_flags: what the code of an app is compiled and linked with besides.
# shim_flags: what the trampolines of libpebble.a are assembled with
#   besides.
# link_flags: what it is linked with besides.
# libraries: what it is linked with after the SDK and its packages.
# relocations: the relocations of a word that holds an address. The watch
#   adds where it loaded the binary to each of them.
# relative: the relocations of what does not depend on where the binary is
#   loaded. A binary with a relocation of neither kind is refused, None
#   leaving them unchecked.
ABI_BUILDS = {
    "armv7m": {
        "toolchain": "arm-none-eabi",
        "prefixes": ("arm-none-eabi-", "arm-pebbleos-eabi-"),
        "flags": ["-mcpu=cortex-m3", "-mthumb"],
        "firmware_flags": ["-mthumb"],
        # Enums are short without a flag, as the EABI has them, and a
        # double is passed in the core registers unless a flag says not.
        "firmware_refused": ["-fno-short-enums", "-mfloat-abi=hard"],
        "app_flags": ["-fPIE"],
        "shim_flags": ["-fPIC"],
        "link_flags": [],
        "libraries": [],
        "relocations": ("R_ARM_ABS32", "R_ARM_TARGET1"),
        "relative": None,
    },
    # RV32IMC with the ilp32 calling convention and soft float: no atomics,
    # no floating point registers, which not every core has.
    "rv32imc": {
        "toolchain": "riscv-none-elf",
        "prefixes": (
            "riscv64-pebbleos-elf-",
            "riscv64-unknown-elf-",
            "riscv-none-elf-",
        ),
        # The march is spelled as the toolchains name their libraries, or
        # one of them links those of its default. The watch sets no global
        # pointer for the small data sections. Enums are as small as their
        # values, as armv7m has them: structures of the SDK hold them.
        "flags": [
            "-march=rv32imc_zicsr_zifencei",
            "-mabi=ilp32",
            "-msmall-data-limit=0",
            "-fshort-enums",
        ],
        "firmware_flags": ["-mabi=ilp32", "-fshort-enums"],
        "firmware_refused": [],
        "app_flags": ["-fPIE"],
        "shim_flags": ["-fPIC"],
        # A linker that relaxes turns what is near address 0, where a binary
        # is linked, into an absolute address, which is not where it is
        # loaded.
        "link_flags": ["-Wl,--no-relax"],
        # The C library by name: what a toolchain links by itself may come
        # with a library for the board, which an app has none of.
        "libraries": ["-nolibc", "-lc", "-lgcc"],
        "relocations": ("R_RISCV_32",),
        "relative": (
            "R_RISCV_NONE",
            "R_RISCV_RELAX",
            "R_RISCV_ALIGN",
            "R_RISCV_BRANCH",
            "R_RISCV_JAL",
            "R_RISCV_CALL",
            "R_RISCV_CALL_PLT",
            "R_RISCV_RVC_BRANCH",
            "R_RISCV_RVC_JUMP",
            "R_RISCV_PCREL_HI20",
            "R_RISCV_PCREL_LO12_I",
            "R_RISCV_PCREL_LO12_S",
            # Through the .got, whose words are relocated.
            "R_RISCV_GOT_HI20",
            "R_RISCV_32_PCREL",
            "R_RISCV_ADD8",
            "R_RISCV_ADD16",
            "R_RISCV_ADD32",
            "R_RISCV_SUB6",
            "R_RISCV_SUB8",
            "R_RISCV_SUB16",
            "R_RISCV_SUB32",
            "R_RISCV_SET6",
            "R_RISCV_SET8",
            "R_RISCV_SET16",
            "R_RISCV_SET32",
            "R_RISCV_SET_ULEB128",
            "R_RISCV_SUB_ULEB128",
        ),
    },
}

# feature: (the define apps are given, the resource tag)
FEATURES = {
    "microphone": ("PBL_MICROPHONE", "mic"),
    "smartstrap": ("PBL_SMARTSTRAP", "strap"),
    "smartstrap_power": ("PBL_SMARTSTRAP_POWER", "strappower"),
    "health": ("PBL_HEALTH", "health"),
    "compass": ("PBL_COMPASS", "compass"),
    "touch": ("PBL_TOUCH", "touch"),
    "rgb_backlight": ("PBL_RGB_BACKLIGHT", None),
    "speaker": ("PBL_SPEAKER", "speaker"),
    "barometer": ("PBL_BAROMETER", "barometer"),
}

# limit: the key the builds read it by, and the Kconfig symbol less PLATFORM_
_LIMITS = {
    "app_binary": "MAX_APP_BINARY_SIZE",
    "app_memory": "MAX_APP_MEMORY_SIZE",
    "worker_memory": "MAX_WORKER_MEMORY_SIZE",
    "resources": "MAX_RESOURCES_SIZE",
    "resources_appstore": "MAX_RESOURCES_SIZE_APPSTORE",
    "resources_appstore_2x": "MAX_RESOURCES_SIZE_APPSTORE_2_X",
    "font_glyph": "MAX_FONT_GLYPH_SIZE",
}
_REQUIRED_LIMITS = tuple(k for k in _LIMITS if k != "resources_appstore_2x")

# What an SDK holds beside its platforms, and the directories of the ABIS.
_SDK_DIRECTORIES = ("cmake", "common")

_FROZEN_LIMITS = {
    "app_binary": 0x10000,
    "app_memory": 0x10000,
    "worker_memory": 0x2800,
    "resources": 0x100000,
    "resources_appstore": 0x40000,
    "font_glyph": 256,
}


def _display(width, height, shape, color):
    return {"width": width, "height": height, "shape": shape, "color": color}


# Platforms whose SDK is frozen: their apps still run, but nothing new is
# exported to them.
FROZEN_DESCRIPTORS = [
    {
        "name": "aplite",
        "abi": "armv7m",
        "display": _display(144, 168, "rect", False),
        "features": ["compass"],
        "limits": dict(
            _FROZEN_LIMITS,
            app_memory=0x6000,
            resources=0x80000,
            resources_appstore=0x20000,
            resources_appstore_2x=0x18000,
        ),
        "frozen_at_revision": 81,
    },
    {
        "name": "basalt",
        "abi": "armv7m",
        "display": _display(144, 168, "rect", True),
        "features": [
            "microphone",
            "smartstrap",
            "smartstrap_power",
            "health",
            "compass",
        ],
        "limits": dict(_FROZEN_LIMITS),
        "frozen_at_revision": 89,
    },
    {
        "name": "chalk",
        "abi": "armv7m",
        "display": _display(180, 180, "round", True),
        "features": [
            "microphone",
            "smartstrap",
            "smartstrap_power",
            "health",
            "compass",
        ],
        "limits": dict(_FROZEN_LIMITS),
        "frozen_at_revision": 89,
    },
    {
        "name": "diorite",
        "abi": "armv7m",
        "display": _display(144, 168, "rect", False),
        "features": ["microphone", "smartstrap", "health"],
        "limits": dict(_FROZEN_LIMITS),
        "frozen_at_revision": 89,
    },
]


class PlatformError(Exception):
    pass


def abi_number(abi):
    """The number a binary of an ABI says it by."""
    return ABI_NUMBERS.get(abi, ABI_UNASSIGNED)


def _effective(flags):
    """What a compiler makes of flags, where the last of a kind wins: the
    value of each -m<name>=<value> and whether each other flag is on."""
    values = {}
    for flag in flags:
        if flag.startswith("-m") and "=" in flag:
            name, value = flag.split("=", 1)
            values[name] = value
        elif flag.startswith("-fno-"):
            values["-f" + flag[len("-fno-") :]] = False
        elif flag == "-marm":
            values["-mthumb"] = False
        elif flag.startswith(("-f", "-m")):
            values[flag] = True
    return values


def _march(march):
    """The base and the extensions of a RISC-V -march, or None if it is
    not spelled as one."""
    first, *rest = march.split("_")
    match = re.fullmatch(r"(rv\d+)([a-z]+)", first)
    if not match:
        return None
    # g stands for what a general purpose processor has.
    letters = match[2].replace("g", "imafd")
    if "g" in match[2]:
        rest += ["zicsr", "zifencei"]
    if letters[0] not in "ie":
        return None
    return match[1] + letters[0], set(letters[1:]) | set(rest)


def firmware_flag_errors(abi, flags):
    """What keeps a firmware compiled with flags from running the binaries
    of an ABI itself, one line each: none if it can."""
    build = ABI_BUILDS[abi]
    wanted, given = _effective(build["firmware_flags"]), _effective(flags)
    errors = []
    for name, value in wanted.items():
        if given.get(name) != value:
            flag = name if value is True else f"{name}={value}"
            errors.append(f"{flag} is missing")
    for flag in build["firmware_refused"]:
        ((name, value),) = _effective([flag]).items()
        if given.get(name) == value:
            errors.append(f"{flag} is set")
    march = _effective(build["flags"]).get("-march")
    if march and march.startswith("rv"):
        app = _march(march)
        firmware = given.get("-march")
        parsed = _march(firmware) if firmware else None
        if firmware and parsed is None:
            errors.append(f"-march={firmware} is not understood")
        elif parsed is None or parsed[0] != app[0]:
            errors.append(f"-march is not {app[0]}")
        else:
            missing = sorted(app[1] - parsed[1])
            if missing:
                errors.append(f"-march lacks {', '.join(missing)}")
    return errors


def abi_prefix(abi, which=shutil.which):
    """The prefix of the tools of the first toolchain on PATH that builds
    for an ABI, or None."""
    for prefix in ABI_BUILDS[abi]["prefixes"]:
        if which(prefix + "gcc"):
            return prefix
    return None


def validate_descriptor(desc):
    """Raise PlatformError unless desc is a platform description."""
    name = desc.get("name")
    if not isinstance(name, str) or not re.fullmatch(r"[a-z][a-z0-9_]*", name):
        raise PlatformError(
            f"platform name {name!r}: lowercase letters, digits and underscores, "
            "starting with a letter"
        )
    if desc.get("abi") not in ABIS:
        raise PlatformError(f"platform {name}: unknown ABI {desc.get('abi')!r}")
    if name in ABIS or name in _SDK_DIRECTORIES:
        raise PlatformError(f"platform name {name!r} is a directory of the SDK")
    display = desc.get("display")
    if not isinstance(display, dict):
        raise PlatformError(f"platform {name}: no display")
    for key in ("width", "height"):
        value = display.get(key)
        if (
            isinstance(value, bool)
            or not isinstance(value, int)
            or not 0 < value < 0x10000
        ):
            raise PlatformError(f"platform {name}: bad display {key} {value!r}")
    if display.get("shape") not in ("rect", "round"):
        raise PlatformError(f"platform {name}: display shape is 'rect' or 'round'")
    if not isinstance(display.get("color"), bool):
        raise PlatformError(f"platform {name}: display color is true or false")
    unknown = sorted(set(desc.get("features", [])) - set(FEATURES))
    if unknown:
        raise PlatformError(f"platform {name}: unknown features {', '.join(unknown)}")
    limits = desc.get("limits", {})
    for key in _REQUIRED_LIMITS:
        value = limits.get(key)
        if isinstance(value, bool) or not isinstance(value, int) or value <= 0:
            raise PlatformError(f"platform {name}: no '{key}' limit")
    unknown = sorted(set(limits) - set(_LIMITS))
    if unknown:
        raise PlatformError(f"platform {name}: unknown limits {', '.join(unknown)}")


def platform_from_descriptor(desc):
    """What the builds read of a platform, from its description."""
    validate_descriptor(desc)
    name = desc["name"]
    display = desc["display"]
    features = desc.get("features", [])
    frozen = desc.get("frozen_at_revision")

    defines = [
        f"PBL_PLATFORM_{name.upper()}",
        "PBL_COLOR" if display["color"] else "PBL_BW",
        "PBL_ROUND" if display["shape"] == "round" else "PBL_RECT",
    ]
    tags = [
        name,
        "color" if display["color"] else "bw",
        display["shape"],
    ]
    # In FEATURES order, whatever order the description lists them in.
    for feature, (define, tag) in FEATURES.items():
        if feature in features:
            defines.append(define)
            if tag:
                tags.append(tag)
    defines += [
        f"PBL_DISPLAY_WIDTH={display['width']}",
        f"PBL_DISPLAY_HEIGHT={display['height']}",
    ]
    tags += [f"{display['width']}w", f"{display['height']}h"]
    if frozen is not None:
        defines.append("PBL_SDK_FROZEN")
    if desc.get("moddable"):
        defines.append("PBL_MODDABLE")

    platform = {
        "NAME": name,
        "ABI": desc["abi"],
        "DEFINES": defines,
        "BUILD_DIR": name,
        "BUNDLE_BIN_DIR": name,
        "ADDITIONAL_TEXT_LINES_FOR_PEBBLE_H": [],
        "TAGS": tags,
        "DESCRIPTOR": desc,
    }
    for key, value in desc["limits"].items():
        platform[_LIMITS[key]] = value
    if frozen is not None:
        platform["FROZEN_AT_REVISION"] = frozen
    if desc.get("moddable"):
        platform["HAS_MODDABLE_XS"] = True
    return platform


def _color_tag(color):
    return "any" if color == "any" else "color" if color else "bw"


def display_class(display):
    """The class of a display: its shape and colour depth, "rect-color". That
    of a flexible binary built for both shapes is "any-color", for both
    colour depths "rect-any", and for every display "any"."""
    if (display["shape"], display["color"]) == ("any", "any"):
        return "any"
    return f"{display['shape']}-{_color_tag(display['color'])}"


# What a flexible binary is given for its code and heap unless its project
# asks for more: what every platform gives.
FLEXIBLE_APP_MEMORY = 0x10000

# The largest display a flexible binary draws to unless its project says
# otherwise: larger than any display there is, so that an app is not laid
# out on one nobody could have tried it on. A larger display shows it as it
# does an app built for a smaller one.
FLEXIBLE_MAX_DISPLAY = (512, 512)

_FLEXIBLE_NAME = re.compile(
    r"(?:(any)|(rect|round|any)-(bw|color|any))((?:\+[a-z]+)*)(?:\.([a-z0-9-]+))?"
)


def flexible_name(shape, color, requires=(), abi=ABIS[0]):
    """The name of a flexible build, and of its directory in a pbw: its
    class and the resource tags of the features it requires,
    "rect-color+mic". One for another ABI than the first ends in that ABI,
    "rect-color+mic.rv32imc"."""
    tags = [FEATURES[f][1] for f in FEATURES if f in requires]
    name = "+".join([display_class({"shape": shape, "color": color}), *tags])
    return name if abi == ABIS[0] else f"{name}.{abi}"


def parse_flexible_name(name):
    """The shape, colour, required features and ABI a flexible build is
    named after, or None if the name is not that of one."""
    m = _FLEXIBLE_NAME.fullmatch(name)
    if not m:
        return None
    abi = m.group(5) or ABIS[0]
    if abi not in ABIS:
        return None
    by_tag = {tag: feature for feature, (_, tag) in FEATURES.items() if tag}
    tags = m.group(4).split("+")[1:]
    if any(tag not in by_tag for tag in tags):
        return None
    requires = [by_tag[tag] for tag in tags]
    shape = m.group(1) or m.group(2)
    color = "any" if m.group(3) in (None, "any") else m.group(3) == "color"
    # One name for one build.
    if name != flexible_name(shape, color, requires, abi):
        return None
    return shape, color, requires, abi


def _flexible_limits(shape, color):
    """What a flexible binary may take: no more than any platform of its
    class gives."""
    of_class = [
        p["DESCRIPTOR"]["limits"]
        for p in pebble_platforms.values()
        if "FROZEN_AT_REVISION" not in p
        and color in ("any", p["DESCRIPTOR"]["display"]["color"])
        and shape in ("any", p["DESCRIPTOR"]["display"]["shape"])
    ] or [_FROZEN_LIMITS]
    limits = {key: min(limits[key] for limits in of_class) for key in _REQUIRED_LIMITS}
    limits["app_binary"] = limits["app_memory"] = FLEXIBLE_APP_MEMORY
    return limits


def flexible_build(shape, color, requires=(), abi=ABIS[0]):
    """What a flexible binary is built with, as the builds read a platform.
    It is of a class instead of a platform, and runs on every display of
    that class: it is given no display size and no platform name. Of the
    features it is only given those it requires, which every watch it runs
    on then has; it asks the watch for the others. One of the shape "any"
    is given no shape either, and asks the watch for that too, as does one
    of the colour "any" for the colour depth.

    One for another ABI than the first is the same binary compiled for it,
    with the same resources: it is given the tags of the first."""
    if abi not in ABIS:
        raise PlatformError(f"unknown ABI {abi!r}")
    unknown = sorted(set(requires) - set(FEATURES))
    if unknown:
        raise PlatformError(f"unknown features {', '.join(unknown)}")
    untagged = sorted(f for f in requires if FEATURES[f][1] is None)
    if untagged:
        raise PlatformError(f"{', '.join(untagged)} cannot be required")
    requires = [f for f in FEATURES if f in requires]
    name = flexible_name(shape, color, requires, abi)
    defines = ["PBL_FLEXIBLE"]
    tags = []
    if color == "any":
        defines.append("PBL_ANY_COLOR")
    else:
        defines.append("PBL_COLOR" if color else "PBL_BW")
        tags.append("color" if color else "bw")
    if shape == "any":
        defines.append("PBL_ANY_SHAPE")
    else:
        defines.append("PBL_ROUND" if shape == "round" else "PBL_RECT")
        tags.append(shape)
    for feature in requires:
        define, tag = FEATURES[feature]
        defines.append(define)
        tags.append(tag)
    limits = _flexible_limits(shape, color)
    platform = {
        "NAME": name,
        "ABI": abi,
        "DEFINES": defines,
        "BUILD_DIR": name,
        "BUNDLE_BIN_DIR": name,
        "ADDITIONAL_TEXT_LINES_FOR_PEBBLE_H": [],
        "TAGS": tags,
        "REQUIRES": requires,
        "FLEXIBLE": True,
        "DESCRIPTOR": {
            "version": DESCRIPTOR_VERSION,
            "name": name,
            "abi": abi,
            "flexible": True,
            "display": {"shape": shape, "color": color},
            "requires": requires,
            "limits": limits,
        },
    }
    for key, value in limits.items():
        platform[_LIMITS[key]] = value
    return platform


def flexible_targets(selectors, installed, package=False):
    """What a flexible project builds, out of the platforms an SDK has:
    without targetPlatforms one binary for every display, "any". An entry
    narrows that down to a class by "rect" or "round" and "color" or "bw",
    with the features its binary cannot run without: "rect~color" is a
    binary for rectangular colour displays, "color" one for colour displays
    of both shapes, "mic" one for every display with a microphone. An entry
    may also name a platform, which is then built for as well.

    A Pebble package is also built for the platforms an entry is for that
    have those features, so that an app built for a platform can use it."""
    live = [p for p in installed if "FROZEN_AT_REVISION" not in pebble_platforms[p]]
    if not live:
        raise PlatformError("This SDK has no platform to build a flexible binary for")

    by_tag = {tag: feature for feature, (_, tag) in FEATURES.items() if tag}
    builds = []

    def add(name):
        if name not in builds:
            builds.append(name)

    for selector in selectors or [""]:
        if selector in pebble_platforms:
            if selector in installed:
                add(selector)
            continue
        tags = set(filter(None, selector.split("~")))
        unknown = sorted(tags - {"rect", "round", "any", "color", "bw"} - set(by_tag))
        if unknown:
            raise PlatformError(
                f"targetPlatforms entry '{selector}': in a flexible project an entry "
                f"names a platform or a class and the features it requires, and "
                f"{', '.join(unknown)} is neither"
            )
        requires = [by_tag[tag] for tag in tags if tag in by_tag]
        shapes, colors = tags & {"rect", "round"}, tags & {"color", "bw"}
        if len(shapes) > 1 or len(colors) > 1 or ("any" in tags and shapes):
            raise PlatformError(
                f"targetPlatforms entry '{selector}': an entry is for one shape or "
                f"both, and for one colour depth or both"
            )
        shape = min(shapes, default="any")
        color = "color" in colors if colors else "any"
        # The platforms of the SDK the binary is for.
        of_class = [
            p
            for p in live
            if shape in ("any", pebble_platforms[p]["DESCRIPTOR"]["display"]["shape"])
            and color in ("any", pebble_platforms[p]["DESCRIPTOR"]["display"]["color"])
        ]
        if not of_class:
            continue
        add(flexible_name(shape, color, requires))
        if package:
            for p in of_class:
                features = pebble_platforms[p]["DESCRIPTOR"].get("features", [])
                if set(requires) <= set(features):
                    add(p)
    return builds


def bezel_platforms(built, installed):
    """Which of an SDK's platforms a project that builds for fixed displays
    does not fill: {platform: the built platform whose binary it shows in a
    bezel, or None if it runs none of them}. A platform the project builds
    for, and a frozen one, is not in it."""
    report = {}
    for name in installed:
        platform = pebble_platforms[name]
        if name in built or "FROZEN_AT_REVISION" in platform:
            continue
        display = platform["DESCRIPTOR"]["display"]
        fitting = []
        for other in built:
            try:
                desc = pebble_platforms[other]["DESCRIPTOR"]
            except KeyError:
                continue
            if desc.get("flexible"):
                continue
            built_for = desc["display"]
            if (
                built_for["shape"] == display["shape"]
                and built_for["width"] <= display["width"]
                and built_for["height"] <= display["height"]
                and (display["color"] or not built_for["color"])
                and desc["limits"]["app_memory"]
                <= platform["DESCRIPTOR"]["limits"]["app_memory"]
            ):
                # The largest, and of those the one of the platform's colours.
                fitting.append(
                    (
                        built_for["width"] * built_for["height"],
                        built_for["color"] == display["color"],
                        other,
                    )
                )
        if any(f[0] == display["width"] * display["height"] for f in fitting):
            continue
        report[name] = max(fitting)[2] if fitting else None
    return report


class _Platforms(dict):
    """The platforms by name. A flexible build is looked up by its name
    like a platform, but is not one of them: it is not listed."""

    def __missing__(self, name):
        parsed = parse_flexible_name(name)
        if parsed is None:
            raise KeyError(name)
        return flexible_build(*parsed)


def descriptor_from_kconfig(symbols):
    """A platform's description out of its Kconfig.platform symbols, given
    as {name: value} without the CONFIG_ prefix; unset bools are left out."""

    def enabled(name):
        return symbols.get(name) in ("1", "y", True, 1)

    def number(name):
        return int(str(symbols[name]), 0)

    desc = {
        "version": DESCRIPTOR_VERSION,
        "name": str(symbols.get("PLATFORM_NAME", "")).strip('"'),
        "abi": str(symbols.get("PLATFORM_ABI", "")).strip('"'),
        "display": _display(
            number("PLATFORM_DISPLAY_WIDTH"),
            number("PLATFORM_DISPLAY_HEIGHT"),
            "round" if enabled("PLATFORM_ROUND") else "rect",
            enabled("PLATFORM_COLOR"),
        ),
        "features": [f for f in FEATURES if enabled(f"PLATFORM_{f.upper()}")],
        "limits": {
            key: number(f"PLATFORM_{symbol}")
            for key, symbol in _LIMITS.items()
            if f"PLATFORM_{symbol}" in symbols
        },
    }
    if enabled("PLATFORM_MODDABLE_XS"):
        desc["moddable"] = True
    validate_descriptor(desc)
    return desc


def kconfig_symbols(kconf):
    """The PLATFORM_* symbols of an evaluated Kconfig, as
    descriptor_from_kconfig takes them."""
    import kconfiglib

    symbols = {}
    for sym in kconf.unique_defined_syms:
        if not sym.name.startswith("PLATFORM_"):
            continue
        if sym.type == kconfiglib.BOOL:
            if sym.tri_value == 2:
                symbols[sym.name] = "1"
        elif sym.str_value:
            symbols[sym.name] = sym.str_value
    return symbols


def _load_kconfig(kconfig_path):
    import kconfiglib

    saved = os.environ.get("srctree")
    os.environ["srctree"] = os.path.dirname(kconfig_path)
    try:
        return kconfiglib.Kconfig(kconfig_path, warn=False)
    finally:
        if saved is None:
            del os.environ["srctree"]
        else:
            os.environ["srctree"] = saved


def kconfig_platform(kconfig_path, choice):
    """Kconfig.platform, evaluated for one of its platforms, by the name of
    its choice symbol."""
    kconf = _load_kconfig(kconfig_path)
    sym = kconf.syms.get(choice)
    if sym is None or sym.choice is None:
        raise PlatformError(f"{choice} is not a platform of {kconfig_path}")
    sym.set_value(2)
    return kconf


def kconfig_descriptors(kconfig_path):
    """The descriptions of the platforms of Kconfig.platform."""
    choices = [
        sym.name
        for sym in _load_kconfig(kconfig_path).unique_defined_syms
        if sym.choice is not None
    ]
    return [
        descriptor_from_kconfig(kconfig_symbols(kconfig_platform(kconfig_path, choice)))
        for choice in choices
    ]


def load_descriptor(path):
    with open(path) as f:
        desc = json.load(f)
    if desc.get("version", DESCRIPTOR_VERSION) > DESCRIPTOR_VERSION:
        raise PlatformError(
            f"{path} is a version {desc['version']} platform description; "
            f"this SDK reads up to version {DESCRIPTOR_VERSION}"
        )
    try:
        validate_descriptor(desc)
    except PlatformError as e:
        raise PlatformError(f"{path}: {e}") from None
    return desc


def sdk_descriptors(sdk_root):
    """The descriptions of the platforms of an SDK: <sdk>/<name>/platform.json."""
    if not os.path.isdir(sdk_root):
        return []
    files = sorted(
        os.path.join(sdk_root, name, "platform.json") for name in os.listdir(sdk_root)
    )
    return [load_descriptor(path) for path in files if os.path.isfile(path)]


def sdk_component(sdk_root, platform_name, component):
    """Where an SDK keeps `component` ("include", "lib") for a platform: in
    the platform's own directory if it has one, otherwise in the directory
    the platforms of its ABI share. A frozen platform has only its own: what
    is shared is of a later revision."""
    platform = pebble_platforms[platform_name]
    directories = [platform_name]
    if "FROZEN_AT_REVISION" not in platform:
        directories.append(platform["ABI"])
    for directory in directories:
        path = os.path.join(sdk_root, directory, component)
        if os.path.exists(path):
            return path
    return None


def _load_platforms():
    here = os.path.dirname(os.path.abspath(__file__))
    descriptors = list(FROZEN_DESCRIPTORS)

    kconfig = os.path.join(os.path.dirname(here), "Kconfig.platform")
    if os.path.isfile(kconfig):
        # A frozen platform the firmware is built for keeps its frozen SDK
        frozen = {desc["name"] for desc in FROZEN_DESCRIPTORS}
        descriptors += [
            desc for desc in kconfig_descriptors(kconfig) if desc["name"] not in frozen
        ]
    else:
        # In an SDK this is <sdk>/common/tools.
        descriptors += sdk_descriptors(os.path.dirname(os.path.dirname(here)))

    return _Platforms(
        (desc["name"], platform_from_descriptor(desc)) for desc in descriptors
    )


def flexible_max_display(asked=None):
    """The largest display a flexible binary draws to, (width, height) with 0
    for a side without a limit: what its project asks for, or what this SDK
    gives a project that does not say."""
    if asked is None:
        return FLEXIBLE_MAX_DISPLAY
    return (asked.get("width", 0), asked.get("height", 0))


def bundle_description(platform_name, app_memory=None, max_display=None):
    """What a pbw says of the platform one of its binaries was built for: the
    part of the platform's description a binary is matched to a watch by. A
    flexible binary has no display size, only the largest it draws to, and
    says what it requires in place of what its platform has; `app_memory`
    and `max_display` are what its project asks for."""
    desc = pebble_platforms[platform_name]["DESCRIPTOR"]
    if desc.get("flexible"):
        display = dict(desc["display"])
        max_width, max_height = flexible_max_display(max_display)
        if max_width:
            display["maxWidth"] = max_width
        if max_height:
            display["maxHeight"] = max_height
        return {
            "version": DESCRIPTOR_VERSION,
            "name": desc["name"],
            "abi": desc["abi"],
            "flexible": True,
            "display": display,
            "requires": list(desc["requires"]),
            "limits": {"app_memory": app_memory or desc["limits"]["app_memory"]},
        }
    return {
        "version": DESCRIPTOR_VERSION,
        "name": desc["name"],
        "abi": desc["abi"],
        "display": dict(desc["display"]),
        "features": [f for f in FEATURES if f in desc.get("features", [])],
        "limits": {"app_memory": desc["limits"]["app_memory"]},
    }


def platform_matches(platform_name, selectors):
    """Whether a platform is one a targetPlatforms list asks for. An entry
    names a platform or the capabilities it has to have, as the tags
    resource file names use: "emery", "round", "color~rect"."""
    # By its own name, which for a flexible build is not one of its tags.
    if platform_name in selectors:
        return True
    try:
        platform = pebble_platforms[platform_name]
    except KeyError:
        return False
    tags = set(platform["TAGS"])
    return any(set(selector.split("~")) <= tags for selector in selectors)


pebble_platforms = _load_platforms()
