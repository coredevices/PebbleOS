#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The steps of the CMake app build (see cmake/pebble.cmake in the SDK).

``configure`` runs when CMake configures the project: it reads
package.json once, writes what does not depend on the sources (appinfo,
message keys, linker inputs) and describes the project to CMake. The other
sub-commands are build steps; they take everything they need from the
project description configure wrote.
"""

import argparse
import copy
import json
import os
import shutil
import struct
import subprocess
import sys
import time
import zlib
from string import Template

SDK_TOOLS = os.path.dirname(os.path.abspath(__file__))
SDK_COMMON = os.path.dirname(SDK_TOOLS)
SDK_ROOT = os.path.dirname(SDK_COMMON)
if SDK_TOOLS not in sys.path:
    sys.path.insert(0, SDK_TOOLS)

import pebble_project
from pebble_project import ProjectError
from pebble_sdk_platform import (
    ABI_BUILDS,
    ABIS,
    EXPERIMENTAL_ABIS,
    PlatformError,
    bezel_platforms,
    bundle_description,
    flexible_name,
    flexible_targets,
    parse_flexible_name,
    pebble_platforms,
    platform_matches,
    sdk_component,
)

# Platforms whose SDK is older than this are 2.x: no PNG resources, and a
# different SDK define.
LAST_2X_SDK_VERSION = (5, 19)

PROJECT_TYPES = {
    None: "app",
    "native": "app",
    "package": "package",
    "moddable": "moddable",
    "plugin": "plugin",
}


def _write_if_changed(path, content):
    """Leave a file alone when its content is already right, so what depends
    on it is not rebuilt."""
    mode = "wb" if isinstance(content, bytes) else "w"
    try:
        with open(path, "rb" if isinstance(content, bytes) else "r") as f:
            if f.read() == content:
                return
    except FileNotFoundError:
        pass
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, mode) as f:
        f.write(content)


def _warn(msg):
    print(f"warning: {msg}", file=sys.stderr)


def _note(msg):
    print(f"note: {msg}", file=sys.stderr)


def _bezel_note(platforms, installed):
    """Tell a project built for fixed displays which watches it does not
    fill."""
    report = bezel_platforms(platforms, installed)
    if not report:
        return
    parts = [f"{p} shows the {b} binary in a bezel" for p, b in report.items() if b]
    none = [p for p, b in report.items() if b is None]
    if none:
        parts.append(f"there is no binary for {', '.join(none)}")
    _note(
        f"this project is built for fixed displays: {'; '.join(parts)}. A watch "
        'with any other display shows it in a bezel too. "flexible": true in '
        "package.json builds it for every display, and `pebble doctor` finds "
        "what in the source stands in the way."
    )


def _load_project(path):
    with open(path) as f:
        return json.load(f)


def _sdk_version(include_dir):
    major = minor = None
    with open(os.path.join(include_dir, "pebble_process_info.h")) as f:
        for line in f:
            if "PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR" in line:
                major = int(line.split()[2], 16)
            elif "PROCESS_INFO_CURRENT_SDK_VERSION_MINOR" in line:
                minor = int(line.split()[2], 16)
    return major, minor


def _for_abi(build, abi):
    """The flexible build that is `build` compiled for another ABI."""
    shape, color, requires, _ = parse_flexible_name(build)
    return flexible_name(shape, color, requires, abi)


def _installed_platforms(sdk_root):
    """The platforms this SDK can build for."""
    platforms = []
    for name in sorted(os.listdir(sdk_root)):
        if name in pebble_platforms and all(
            sdk_component(sdk_root, name, p)
            for p in ("include/pebble.h", "lib/libpebble.a")
        ):
            platforms.append(name)
    return platforms


# --- configure ----------------------------------------------------------------


def _app_memory(info):
    """What a flexible project asks for its code and heap, or None."""
    app_memory = info.get("appMemory")
    if app_memory is None:
        return None
    if not info.get("flexible"):
        raise ProjectError(
            "appMemory is for flexible projects: a platform gives what it gives"
        )
    if (
        isinstance(app_memory, bool)
        or not isinstance(app_memory, int)
        or not 0 < app_memory <= 0xFFFF * 1024
        or app_memory % 1024
    ):
        raise ProjectError("appMemory is a number of bytes, a multiple of 1024")
    return app_memory


def _max_display(info):
    """The largest display a flexible project asks to draw to, or None."""
    max_display = info.get("maxDisplay")
    if max_display is None:
        return None
    if not info.get("flexible"):
        raise ProjectError(
            "maxDisplay is for flexible projects: a platform has the display it has"
        )
    if not (
        isinstance(max_display, dict)
        and set(max_display) <= {"width", "height"}
        and all(
            isinstance(side, int) and not isinstance(side, bool) and 0 <= side <= 0xFFFF
            for side in max_display.values()
        )
    ):
        raise ProjectError(
            'maxDisplay is {"width": pixels, "height": pixels}, 0 for no limit'
        )
    return max_display


def _flexible_builds(info, installed, sdk_root, package=False):
    """What a flexible project builds."""
    try:
        builds = flexible_targets(info.get("targetPlatforms"), installed, package)
    except PlatformError as e:
        raise ProjectError(str(e)) from None
    if builds and sdk_component(sdk_root, builds[0], "include/pebble.h") is None:
        raise ProjectError("This SDK cannot build flexible binaries")
    # A binary that asks for more than every watch of its class gives runs
    # on none of them.
    app_memory = info.get("appMemory") or 0
    for build in builds:
        desc = pebble_platforms[build]["DESCRIPTOR"]
        if not desc.get("flexible"):
            continue
        gives = [
            pebble_platforms[p]["MAX_APP_MEMORY_SIZE"]
            for p in installed
            if "FROZEN_AT_REVISION" not in pebble_platforms[p]
            and desc["display"]["shape"]
            in ("any", pebble_platforms[p]["DESCRIPTOR"]["display"]["shape"])
            and desc["display"]["color"]
            in ("any", pebble_platforms[p]["DESCRIPTOR"]["display"]["color"])
        ]
        if gives and app_memory > max(gives):
            _warn(
                f"appMemory is {app_memory} bytes, and no platform of this SDK that "
                f"{build} is for gives more than {max(gives)}: that binary runs on none"
            )
    return builds


class _Bld:
    """What the resource generators expect of their build context."""

    def __init__(
        self, project_dir, build_dir, platform, breakpoint_size=None, variant=None
    ):
        import wafshim

        self.env = wafshim.Env(PLATFORM_NAME=_resource_platform(platform, variant))
        if breakpoint_size is not None:
            self.env.RESOURCE_BREAKPOINT = breakpoint_size
        self.variant = ""
        self.path = wafshim.Node(project_dir, bld_root=build_dir, src_root=project_dir)

    def fatal(self, msg):
        raise ProjectError(msg)


# The displays a pack is for beside their size, as (round, colour): one of
# (False, False) is for every display.
_EVERY_DISPLAY = (False, False)


def _resource_variants(platform):
    """The kinds of display a build has resources of its own for, the one
    every display takes first. A binary built for both shapes or colour
    depths is installed with those of the watch's."""
    display = pebble_platforms[platform]["DESCRIPTOR"]["display"]
    rounds = [False, True] if display["shape"] == "any" else [False]
    colors = [False, True] if display["color"] == "any" else [False]
    return [(r, c) for r in rounds for c in colors]


def _resource_platform(platform, variant=None):
    """The build a binary's resources are made as those of. One built for
    both shapes or colour depths has those of the build for one of each:
    rectangular and black and white, unless the variant says otherwise."""
    desc = pebble_platforms[platform]["DESCRIPTOR"]
    if not desc.get("flexible"):
        return platform
    is_round, color = variant or _EVERY_DISPLAY
    display = desc["display"]
    shape = display["shape"]
    if shape == "any":
        shape = "round" if is_round else "rect"
    if display["color"] != "any":
        color = display["color"]
    return flexible_name(shape, color, desc["requires"])


def _load_generators():
    """The resource types an app can declare."""
    import resources.resource_map.resource_generator_bitmap
    import resources.resource_map.resource_generator_font
    import resources.resource_map.resource_generator_pbi
    import resources.resource_map.resource_generator_png
    import resources.resource_map.resource_generator_raw  # noqa: F401


def _default_breakpoint(project, platform):
    """The display size the resources of a build are picked for, when size
    tags are breakpoints: None in a project that is not flexible. A flexible
    binary's default pack is for the smallest display, a binary for a
    platform gets what a flexible one would on that platform's display."""
    if not project["info"].get("flexible"):
        return None
    display = pebble_platforms[platform]["DESCRIPTOR"]["display"]
    return (display.get("width", 0), display.get("height", 0))


def _chosen_pack(packs, display, default, variant=_EVERY_DISPLAY):
    """What a display gets of [((min width, min height), pack, variant)],
    where a pack without a variant is for every display: of the packs for
    its kind of display and size, one for its shape before one for every
    shape, then one for colour displays, then the one for the largest
    width, then height. Otherwise the default. This is the rule of
    whatever installs the app."""
    fits = []
    for size, pack, *marks in packs:
        marks = marks[0] if marks else _EVERY_DISPLAY
        if (
            size[0] <= display[0]
            and size[1] <= display[1]
            and all(has or not asks for asks, has in zip(marks, variant))
        ):
            fits.append((marks, size, pack))
    return max(fits, key=lambda p: p[:2])[2] if fits else default


def _resource_breakpoints(project, platform):
    """The display sizes a flexible binary gets a resource pack of its own
    for, smallest first: what the size tags of the project's resource files
    combine to. Not all of them need differ in what they hold."""
    from resources.find_resource_filename import size_of_tags

    if not project["platforms"][platform].get("flexible"):
        return []
    widths, heights = {0}, {0}
    root = os.path.join(project["project_dir"], project["resources_dir"])
    for _, dirs, files in os.walk(root):
        dirs.sort()
        for name in files:
            (width, height), _ = size_of_tags(os.path.splitext(name)[0].split("~")[1:])
            widths.add(width)
            heights.add(height)
    for kinds in _package_resource_kinds(project, platform).values():
        for (width, height), _, _ in kinds:
            widths.add(width)
            heights.add(height)
    return sorted((w, h) for w in widths for h in heights if (w, h) != (0, 0))


def _pack_name(breakpoint_size, variant=_EVERY_DISPLAY):
    """app_resources~200w~228h.pbpack, app_resources~round~color~200w.pbpack"""
    width, height = breakpoint_size
    tags = [tag for tag, marked in zip(("round", "color"), variant) if marked]
    tags += ([f"{width}w"] if width else []) + ([f"{height}h"] if height else [])
    return "~".join(["app_resources", *tags]) + ".pbpack"


def _kind_dir(breakpoint_size, variant=_EVERY_DISPLAY):
    """~round~color~200w: where a package keeps what a resource is for one
    kind and size of display, named as the pack of an app is."""
    return os.path.splitext(_pack_name(breakpoint_size, variant))[0].removeprefix(
        "app_resources"
    )


def _kind_of_dir(name):
    """The (size, variant) a package's directory of resources is for, or
    None if it is none of those."""
    from resources.find_resource_filename import size_of_tags

    if not name.startswith("~"):
        return None
    size, others = size_of_tags(name.split("~")[1:])
    if not others <= {"round", "color"}:
        return None
    return size, ("round" in others, "color" in others)


def _resource_definitions(project, platform, breakpoint_size=None, variant=None):
    """The resources the project declares for one platform, as resource
    definitions, with the per-platform compatibility rewrites applied. For
    a flexible binary, those of its pack for displays of at least
    breakpoint_size, and of the kind `variant` if it is built for more
    than one."""
    from resources.resource_map import resource_generator

    _load_generators()
    if breakpoint_size is None:
        breakpoint_size = _default_breakpoint(project, platform)
    bld = _Bld(
        project["project_dir"],
        project["build_dir"],
        platform,
        breakpoint_size,
        variant,
    )
    sdk_version = tuple(project["platforms"][platform]["sdk_version"])
    definitions = []
    for r in project["resources"]:
        if r.get("type") == "js":
            raise ProjectError(f"Resource {r['name']}: JS resources are not supported")
        for d in resource_generator.definitions_from_dict(
            bld, r, project["resources_dir"]
        ):
            if not d.is_in_target_platform(bld):
                continue
            if d.type == "png-trans":
                # One png-trans entry stands for two resources, a white and a
                # black mask, each with its own ID.
                for suffix in ("WHITE", "BLACK"):
                    masked = copy.deepcopy(d)
                    masked.name = f"{d.name}_{suffix}"
                    definitions.append(masked)
                continue
            if d.type == "png" and sdk_version <= LAST_2X_SDK_VERSION:
                d.type = "pbi"
            definitions.append(d)

    if project["type"] == "moddable":
        from resources.types.resource_definition import ResourceDefinition

        mod = _mod_path(project, platform)
        definitions.append(
            ResourceDefinition(
                type="raw", name="MOD", file=mod, target_platforms=[platform]
            )
        )
    return definitions


def _mod_path(project, platform):
    return os.path.join(project["build_dir"], "mods", platform, "mc.xsa")


def _package_build(lib, platform):
    """The build of a Pebble package that goes into a build of the project,
    or None. A flexible binary that requires features also takes what the
    package built for its class without them: that asks the watch for the
    features, which only costs the check."""
    include_dir = os.path.join(lib["path"], "include", lib["name"])
    if os.path.isdir(os.path.join(include_dir, platform)):
        return platform
    parsed = parse_flexible_name(platform)
    if not parsed or not os.path.isdir(include_dir):
        return None
    # Of the package's builds for the class, the one that requires the most
    # of what this binary requires.
    best = None
    for name in sorted(os.listdir(include_dir)):
        other = parse_flexible_name(name)
        if (
            not other
            or other[:2] != parsed[:2]
            or other[3] != parsed[3]
            or not set(other[2]) <= set(parsed[2])
        ):
            continue
        if best is None or len(other[2]) > len(parse_flexible_name(best)[2]):
            best = name
    return best


def _required_package_build(lib, platform):
    build = _package_build(lib, platform)
    if build is None:
        hint = ""
        if parse_flexible_name(platform):
            hint = ": it has to be built as a flexible project too"
        raise ProjectError(
            f"The Pebble package '{lib['name']}' doesn't support the '{platform}' "
            f"platform{hint}"
        )
    return build


def _first_abi(platform):
    """The build whose resources a build has: itself, or for a flexible build
    of another ABI the one of the first it is compiled from."""
    if parse_flexible_name(platform):
        return _for_abi(platform, ABIS[0])
    return platform


def _package_resources(project, platform):
    """The resources the project's Pebble packages bring for one platform, as
    {name: .reso path}."""
    platform = _first_abi(platform)
    resos = {}
    for lib in project["libraries"]:
        media = lib.get("pebble", {}).get("resources", {}).get("media")
        if not media:
            continue
        build = _required_package_build(lib, platform)
        resources_dir = os.path.join(lib["path"], "resources", build)
        if not os.path.isdir(resources_dir):
            raise ProjectError(
                f"Package {lib['name']} is missing resources for the {platform} platform"
            )
        for resource in media:
            # What the package's build has, which is not this one's when the
            # package was built without its features.
            if not platform_matches(build, resource.get("targetPlatforms", [build])):
                continue
            reso = os.path.join(
                resources_dir, f"{resource['file']}.{resource['name']}.reso"
            )
            if not os.path.exists(reso):
                raise ProjectError(
                    f"Package {lib['name']} is missing the {resource['name']} resource for "
                    f"the {platform} platform"
                )
            resos[resource["name"]] = reso
    return resos


def _package_resource_kinds(project, platform):
    """What the project's Pebble packages bring for a kind or size of
    display beside _package_resources, as {name: [(size, path, variant)]}
    in the form _chosen_pack takes."""
    platform = _first_abi(platform)
    kinds = {}
    for lib in project.get("libraries", []):
        media = lib.get("pebble", {}).get("resources", {}).get("media")
        build = media and _package_build(lib, platform)
        if not build:
            continue
        resources_dir = os.path.join(lib["path"], "resources", build)
        if not os.path.isdir(resources_dir):
            continue
        for name in sorted(os.listdir(resources_dir)):
            kind = _kind_of_dir(name)
            if kind is None:
                continue
            for resource in media:
                reso = os.path.join(
                    resources_dir, name, f"{resource['file']}.{resource['name']}.reso"
                )
                if os.path.exists(reso):
                    kinds.setdefault(resource["name"], []).append(
                        (kind[0], reso, kind[1])
                    )
    return kinds


def _package_resources_for(lib_resos, kinds, breakpoint_size, variant):
    """The package resources a pack for a kind and size of display has, in
    the order of lib_resos."""
    return [
        _chosen_pack(kinds.get(name, []), breakpoint_size, default, variant)
        for name, default in lib_resos.items()
    ]


def _resource_inputs(project, platform):
    inputs = []
    for variant in _resource_variants(platform):
        for breakpoint_size in [None, *_resource_breakpoints(project, platform)]:
            for d in _resource_definitions(project, platform, breakpoint_size, variant):
                inputs.extend(
                    os.path.join(project["project_dir"], s) for s in d.sources
                )
    inputs.extend(_package_resources(project, platform).values())
    for kinds in _package_resource_kinds(project, platform).values():
        inputs.extend(path for _, path, _ in kinds)
    return sorted(set(inputs))


def _cmake_value(values):
    if isinstance(values, bool):
        return "TRUE" if values else "FALSE"
    if not isinstance(values, (list, tuple)):
        values = [values]
    items = []
    for v in values:
        v = str(v)
        if ";" in v:
            raise ProjectError(f"'{v}': paths and values cannot contain ';'")
        items.append(v.replace("\\", "/").replace('"', '\\"').replace("$", "\\$"))
    return '"' + ";".join(items) + '"'


def _package_archive(lib, platform):
    """The archive a Pebble package ships for a platform."""
    scope, _, name = lib["name"].rpartition("/")
    archive = os.path.join(lib["path"], "binaries", platform, scope, f"lib{name}.a")
    return archive if os.path.exists(archive) else None


def _abi_builds(asked, sdk_root, platforms, libraries, flexible):
    """What a project is also built for beside the first ABI, as {ABI: its
    builds}: each of its flexible binaries, for every other ABI the SDK has.
    One no watch runs yet is only built when asked for."""
    unknown = sorted(set(asked) - set(ABIS[1:]))
    if unknown:
        raise ProjectError(
            f"PEBBLE_ABIS names {', '.join(unknown)}: pick from {', '.join(ABIS[1:])}"
        )
    if asked and not flexible:
        raise ProjectError(
            "PEBBLE_ABIS: only a flexible project is built for other ABIs"
        )
    flexible_builds = [
        p for p in platforms if pebble_platforms[p]["DESCRIPTOR"].get("flexible")
    ]
    builds = {}
    for abi in ABIS[1:]:
        if abi in EXPERIMENTAL_ABIS and abi not in asked:
            continue
        names = [_for_abi(p, abi) for p in flexible_builds]
        if not names:
            continue
        missing = None
        if not os.path.isfile(os.path.join(sdk_root, abi, "lib", "libpebble.a")):
            missing = f"This SDK cannot build for {abi}"
        for lib in libraries:
            if "pebble" in lib and any(_package_build(lib, n) is None for n in names):
                missing = f"The Pebble package '{lib['name']}' is not built for {abi}"
        if missing and abi in asked:
            raise ProjectError(missing)
        if missing:
            _warn(f"{missing}: not building for it")
            continue
        builds[abi] = names
    return builds


def configure(args):
    project_dir = os.path.abspath(args.project_dir)
    build_dir = os.path.abspath(args.build_dir)
    sdk_root = os.path.abspath(args.sdk)
    # The resource generators look files up relative to the project.
    os.chdir(project_dir)

    package_json = os.path.join(project_dir, "package.json")
    if not os.path.exists(package_json):
        if os.path.exists(os.path.join(project_dir, "appinfo.json")):
            raise ProjectError(
                "appinfo.json projects build with waf only: run `pebble convert-project` "
                "to move to package.json"
            )
        raise ProjectError(f"Could not find {package_json}")
    with open(package_json) as f:
        info_json = json.load(f)
    if "pebble" not in info_json:
        raise ProjectError('package.json has no "pebble" object')

    project_type = PROJECT_TYPES.get(info_json["pebble"].get("projectType"))
    if project_type is None:
        raise ProjectError(
            f"projectType '{info_json['pebble']['projectType']}' does not build with CMake"
        )

    configure_depends = [package_json]

    if project_type == "package":
        info = info_json["pebble"]
        info["name"] = info_json["name"]
        pebble_project.validate_message_keys_object(info, "package.json")
        resources_dir = "src/resources"
    else:
        info = pebble_project.app_info_from_package_json(info_json)
        pebble_project.validate_manifest_version(info)
        pebble_project.validate_plugin(info, project_dir)
        info.setdefault("manifestVersion", 2)
        if project_type == "plugin":
            # Nothing to install on the watch, but the phone app still reads these.
            info.setdefault("resources", {"media": []})
            info.setdefault("watchapp", {"watchface": False})
        resources_dir = "resources"

    # Pebble packages, and the packages they depend on in turn.
    libraries = []
    lib_dir = os.path.join(project_dir, "node_modules")
    pending = list(info_json.get("dependencies", {}))
    seen = set()
    while pending:
        name = pending.pop(0)
        if name in seen:
            continue
        seen.add(name)
        unpack_dir = os.path.join(build_dir, "packages", name)
        lib, deps = pebble_project.resolve_package(lib_dir, name, unpack_dir)
        libraries.append(lib)
        pending.extend(deps)
        configure_depends.append(os.path.join(lib_dir, name, "package.json"))
        if "pebble" in lib:
            configure_depends.append(os.path.join(lib_dir, name, "dist.zip"))

    message_keys, block_keys = {}, []
    if project_type != "plugin":
        message_keys, block_keys = pebble_project.assign_message_keys(
            info, libraries, project_type == "package"
        )
        info["messageKeys"] = message_keys
        # Older phone apps read the keys from appKeys.
        info["appKeys"] = dict(message_keys)

    # Platforms.
    installed = _installed_platforms(sdk_root)
    # In the order they are asked for; an entry may ask for capabilities, and
    # so for several platforms.
    requested = info.get("targetPlatforms") or installed
    # The ABI this build compiles for: another than the first in the build
    # the first one's makes for it, of the flexible binaries alone.
    abi = args.abi or ABIS[0]
    if abi not in ABIS:
        raise ProjectError(f"PEBBLE_ABI is {abi}: pick from {', '.join(ABIS)}")
    app_memory = _app_memory(info)
    _max_display(info)
    platforms, names = [], []
    if info.get("flexible") and project_type == "moddable":
        raise ProjectError("A Moddable project cannot be flexible yet")
    if info.get("flexible"):
        platforms = _flexible_builds(
            info, installed, sdk_root, project_type == "package"
        )
        # What installs the pbw only knows platforms by name.
        names = [p for p in platforms if p in pebble_platforms]
    else:
        if abi != ABIS[0]:
            raise ProjectError("Only a flexible project is built for another ABI")
        for selector in requested:
            matched = [p for p in installed if platform_matches(p, [selector])]
            platforms += [p for p in matched if p not in platforms]
            # What installs the pbw only knows platforms by name.
            by_name = selector in pebble_platforms or not matched
            names += [n for n in ([selector] if by_name else matched) if n not in names]
    if "targetPlatforms" in info:
        info["targetPlatforms"] = names
    if abi != ABIS[0]:
        platforms = [
            _for_abi(p, abi)
            for p in platforms
            if pebble_platforms[p]["DESCRIPTOR"].get("flexible")
        ]
    if args.platforms:
        unknown = sorted(set(args.platforms) - set(platforms))
        if unknown:
            raise ProjectError(
                f"PEBBLE_PLATFORMS names {', '.join(unknown)}, which this project does not "
                f"target or this SDK does not have: pick from {', '.join(platforms)}"
            )
        platforms = [p for p in platforms if p in args.platforms]
    if project_type == "plugin":
        platforms = []
    elif not platforms:
        raise ProjectError(
            f"No valid targetPlatforms specified in package.json. Valid options are "
            f"{', '.join(installed)}"
        )

    if (
        platforms
        and project_type == "app"
        and not info.get("flexible")
        and not args.platforms
    ):
        _bezel_note(platforms, installed)

    abi_builds = {}
    if abi == ABIS[0] and project_type in ("app", "package"):
        abi_builds = _abi_builds(
            args.abis or [], sdk_root, platforms, libraries, info.get("flexible")
        )

    platform_info = {}
    for p in platforms:
        desc = pebble_platforms[p]
        include_dir = sdk_component(sdk_root, p, "include")
        if include_dir is None:
            raise ProjectError(f"This SDK cannot build for {desc['ABI']}")
        major, minor = _sdk_version(include_dir)
        platform_info[p] = {
            "abi": desc["ABI"],
            "sdk_include": include_dir,
            "sdk_lib": sdk_component(sdk_root, p, "lib"),
            "sdk_version": [major, minor],
            "frozen": "FROZEN_AT_REVISION" in desc,
            "defines": desc["DEFINES"],
            "bundle_dir": desc["BUNDLE_BIN_DIR"],
            "max_app_memory_size": desc["MAX_APP_MEMORY_SIZE"],
            "max_worker_memory_size": desc["MAX_WORKER_MEMORY_SIZE"],
            "max_app_binary_size": desc["MAX_APP_BINARY_SIZE"],
            "flexible": desc.get("FLEXIBLE", False),
            "max_resources_size": desc["MAX_RESOURCES_SIZE"],
            "max_resources_size_appstore": desc["MAX_RESOURCES_SIZE_APPSTORE"],
        }
        # A flexible binary is given what its project asks for.
        if desc.get("FLEXIBLE") and app_memory:
            platform_info[p]["max_app_memory_size"] = app_memory
            platform_info[p]["max_app_binary_size"] = app_memory

    # A resource for platforms by name is in none of the flexible binaries,
    # whose code then has no ID for it.
    flexible_builds = [p for p in platforms if platform_info[p]["flexible"]]
    by_name = [
        r.get("name", "?")
        for r in info.get("resources", {}).get("media", [])
        if flexible_builds
        and any(t in installed for t in r.get("targetPlatforms") or [])
        and not any(platform_matches(p, r["targetPlatforms"]) for p in flexible_builds)
    ]
    if by_name:
        _warn(
            f"{', '.join(by_name)}: targeted at platforms by name, so in no flexible "
            'binary. Say what a resource is for with tags, as in "color~rect", or drop '
            "its targetPlatforms"
        )

    project = {
        "type": project_type,
        "name": info["name"],
        "project_dir": project_dir,
        "build_dir": build_dir,
        "info": info,
        "resources_dir": resources_dir,
        "resources": info.get("resources", {}).get("media", []),
        "published_media": info.get("resources", {}).get("publishedMedia", []),
        "libraries": libraries,
        "message_keys": message_keys,
        "block_message_keys": block_keys,
        "platforms": platform_info,
        "abi": abi,
        # The builds for the other ABIs, each in <build>/abi/<ABI>.
        "abi_builds": abi_builds,
    }
    # Which file each resource comes from on each platform. Recorded here, so
    # that a different pick (a ~color variant added, say) rebuilds them.
    for p, pinfo in platform_info.items():
        pinfo["resource_inputs"] = _resource_inputs(project, p)

    menu_icons = {r["name"] for r in project["resources"] if r.get("menuIcon")}
    checked = set()
    for p in platform_info:
        for d in _resource_definitions(project, p):
            if d.name in menu_icons and d.sources[0] not in checked:
                checked.add(d.sources[0])
                if not _fits(d.sources[0], (25, 25)):
                    _warn(f"menuIcon {d.sources[0]} is larger than 25 x 25")

    # Stamped into the binaries and the pbw. Nothing depends on it: a
    # reconfigure does not rebuild them.
    _write_if_changed(
        os.path.join(build_dir, "pebble", "timestamp"),
        str(args.timestamp or int(time.time())),
    )
    _write_if_changed(
        os.path.join(build_dir, "pebble", "project.json"),
        json.dumps(project, indent=2, sort_keys=True),
    )

    # Inputs that do not depend on the sources.
    include_dir = os.path.join(build_dir, "include")
    _write_if_changed(
        os.path.join(include_dir, "message_keys.auto.h"),
        pebble_project.message_keys_header(message_keys),
    )
    if project_type != "package":
        if message_keys:
            _write_if_changed(
                os.path.join(build_dir, "src", "message_keys.auto.c"),
                pebble_project.message_keys_definitions(message_keys),
            )
            _write_if_changed(
                os.path.join(build_dir, "js", "message_keys.json"),
                pebble_project.message_keys_json(message_keys),
            )
        _write_if_changed(
            os.path.join(build_dir, "appinfo.json"),
            json.dumps(
                pebble_project.appinfo_json(info, libraries, block_keys), indent=4
            ),
        )

    from generate_appinfo import generate_appinfo_c

    template = os.path.join(SDK_COMMON, "pebble_app.ld.template")
    with open(template) as f:
        ldscript_template = f.read()
    with open(os.path.join(SDK_COMMON, "pebble_app_init_arrays.ld")) as f:
        init_arrays = f.read()
    configure_depends.append(template)

    for p, pinfo in platform_info.items():
        platform_dir = os.path.join(build_dir, p)
        _write_if_changed(
            os.path.join(platform_dir, "pebble_app.ld"),
            ldscript_template.replace(
                "@MAX_APP_MEMORY_SIZE@", str(pinfo["max_app_memory_size"])
            ).replace("@INIT_ARRAYS@", "" if pinfo["frozen"] else init_arrays),
        )
        if project_type != "package":
            appinfo = dict(info)
            appinfo["shortName"] = pebble_project.truncate_to_32_bytes(
                appinfo["shortName"]
            )
            appinfo["companyName"] = pebble_project.truncate_to_32_bytes(
                appinfo["companyName"]
            )
            tmp = os.path.join(platform_dir, "appinfo.auto.c.tmp")
            generate_appinfo_c(appinfo, tmp, p)
            with open(tmp) as f:
                _write_if_changed(
                    os.path.join(platform_dir, "appinfo.auto.c"), f.read()
                )
            os.remove(tmp)

    # A file added next to a resource can change which one a platform picks.
    resources_root = os.path.join(project_dir, resources_dir)
    if os.path.isdir(resources_root):
        for root, dirs, _ in os.walk(resources_root):
            dirs.sort()
            configure_depends.append(root)

    out = []

    def emit(name, value):
        out.append(f"set({name} {_cmake_value(value)})")

    emit("PEBBLE_PROJECT_TYPE", project_type)
    emit("PEBBLE_PROJECT_NAME", info["name"])
    emit("PEBBLE_FLEXIBLE", bool(info.get("flexible")))
    emit("PEBBLE_PLATFORMS", platforms)
    emit("PEBBLE_ABI", abi)
    emit("PEBBLE_ABI_NESTED", abi != ABIS[0])
    emit("PEBBLE_ABI_TOOLCHAIN", ABI_BUILDS[abi]["toolchain"])
    emit("PEBBLE_ABI_PREFIXES", list(ABI_BUILDS[abi]["prefixes"]))
    emit("PEBBLE_ABI_FLAGS", ABI_BUILDS[abi]["flags"] + ABI_BUILDS[abi]["app_flags"])
    emit("PEBBLE_ABI_LINK_FLAGS", ABI_BUILDS[abi]["link_flags"])
    emit("PEBBLE_ABI_LIBRARIES", ABI_BUILDS[abi]["libraries"])
    emit("PEBBLE_EXTRA_ABIS", list(abi_builds))
    for other, builds in abi_builds.items():
        emit(f"PEBBLE_ABI_{other}_PLATFORMS", builds)
    emit("PEBBLE_MESSAGE_KEYS", bool(message_keys))
    emit("PEBBLE_ENABLE_MULTI_JS", bool(info.get("enableMultiJS", False)))
    emit("PEBBLE_JS_ENTRY", (info.get("main") or {}).get("pkjs", ""))
    emit(
        "PEBBLE_BUNDLED_FILES",
        [os.path.join(project_dir, p) for p in pebble_project.bundled_file_paths(info)],
    )
    emit("PEBBLE_PACKAGE_JS", [js for lib in libraries for js in lib["js_paths"]])
    emit("PEBBLE_CONFIGURE_DEPENDS", configure_depends)
    for p, pinfo in platform_info.items():
        sdk_version = tuple(pinfo["sdk_version"])
        emit(f"PEBBLE_{p}_SDK_INCLUDE", pinfo["sdk_include"])
        emit(f"PEBBLE_{p}_SDK_LIB", pinfo["sdk_lib"])
        emit(f"PEBBLE_{p}_FROZEN", pinfo["frozen"])
        emit(
            f"PEBBLE_{p}_DEFINES",
            pinfo["defines"]
            + ["PBL_SDK_2" if sdk_version <= LAST_2X_SDK_VERSION else "PBL_SDK_3"],
        )
        # pebble.h declares the time API, which libc's time.h must not
        # redefine.
        emit(f"PEBBLE_{p}_OWN_TIME_H", sdk_version > LAST_2X_SDK_VERSION)
        emit(f"PEBBLE_{p}_RESOURCE_INPUTS", pinfo["resource_inputs"])
        pebble_libs = [lib for lib in libraries if "pebble" in lib]
        includes = []
        for lib in pebble_libs:
            lib_include = os.path.join(lib["path"], "include")
            lib_build = _required_package_build(lib, p)
            includes += [lib_include, os.path.join(lib_include, lib["name"], lib_build)]
        emit(f"PEBBLE_{p}_PACKAGE_INCLUDES", includes)
        borrowed = [
            lib["name"] for lib in pebble_libs if _required_package_build(lib, p) != p
        ]
        if borrowed:
            _note(
                f"{p} links what {', '.join(borrowed)} built without all the features it "
                "requires. That is right for a package that asks for features with "
                "PBL_IF_<FEATURE>_ELSE or platform_has_feature(), and not for one that "
                "decides with #ifdef."
            )
        archives = []
        for lib in pebble_libs:
            if os.path.isdir(os.path.join(lib["path"], "binaries")):
                archive = _package_archive(lib, _required_package_build(lib, p))
                if archive is None:
                    raise ProjectError(
                        f"Package {lib['name']} is missing a binary for the {p} platform"
                    )
                archives.append(archive)
        emit(f"PEBBLE_{p}_PACKAGE_ARCHIVES", archives)

    _write_if_changed(
        os.path.join(build_dir, "pebble", "project.cmake"), "\n".join(out) + "\n"
    )


# --- resources ----------------------------------------------------------------


def _timeline_table(project, platform, id_mapping, out_path):
    """The table the firmware maps publishedMedia IDs to resource IDs with,
    as a resource."""
    from resources.types.resource_definition import ResourceDefinition
    from resources.types.resource_object import ResourceObject

    lib_media = [
        m
        for lib in project["libraries"]
        for m in lib.get("pebble", {}).get("resources", {}).get("publishedMedia", [])
    ]
    table = []
    for item in copy.deepcopy(project["published_media"]):
        timeline = item.get("timeline", {})
        if "glance" in item:
            if "tiny" in timeline and timeline["tiny"] != item["glance"]:
                raise ProjectError(
                    f"Resource {item['name']} in publishedMedia specifies different values "
                    "for ['glance'] and ['timeline']['tiny']: these must match."
                )
            timeline["tiny"] = item["glance"]
        elif "tiny" not in timeline:
            if "alias" not in item:
                raise ProjectError(
                    f"Resource {item['name']} in publishedMedia is missing values for "
                    "['glance'] and ['timeline']['tiny']."
                )
            for definition in lib_media:
                if definition["name"] == item["alias"]:
                    timeline = dict(definition.get("timeline", {}))
                    if "glance" in definition:
                        timeline.setdefault("tiny", definition["glance"])
                    break
            else:
                raise ProjectError(
                    f"No resource for alias '{item['alias']}' exists in installed packages"
                )
        while item["id"] >= len(table):
            table.append({"tiny": 0, "small": 0, "large": 0})
        for size, res_id in timeline.items():
            if res_id not in id_mapping:
                raise ProjectError(
                    f"Invalid resource ID {res_id} specified in publishedMedia"
                )
            table[item["id"]][size] = id_mapping[res_id]

    data = b"TLUT" + b"".join(
        struct.pack("<III", r["tiny"], r["small"], r["large"]) for r in table
    )
    from wafshim import Node

    ResourceObject(ResourceDefinition("raw", "TIMELINE_LUT", ""), data).dump(
        Node(out_path)
    )


def _fits(path, max_size):
    width, height = pebble_project.image_dimensions(path)
    return width <= max_size[0] and height <= max_size[1]


def _check_published_media(project, platform, files):
    """Published media must have IDs, unique ones, and images small enough
    for where they show."""
    max_sizes = {
        "glance": (25, 25),
        "tiny": (25, 25),
        "small": (50, 50),
        "large": (80, 80),
    }
    used_ids = set()
    for item in project["published_media"]:
        if "id" not in item:
            if project["type"] == "package":
                continue
            raise ProjectError(
                f"Missing 'id' attribute for publishedMedia item '{item['name']}'"
            )
        if item["id"] in used_ids:
            raise ProjectError(
                "Cannot specify multiple resources with the same publishedMedia ID. Please "
                f"modify your publishedMedia items to only use the ID {item['id']} once"
            )
        used_ids.add(item["id"])
        uses = [("glance", item["glance"])] if "glance" in item else []
        uses += list(item.get("timeline", {}).items())
        for size, res_id in uses:
            if res_id not in files:
                raise ProjectError(
                    f"No resource '{res_id}' found for publishedMedia use."
                )
            if not _fits(files[res_id], max_sizes[size]):
                _warn(
                    f"publishedMedia item '{item['name']}' uses resource '{res_id}' for "
                    f"'{size}', which exceeds the maximum of {max_sizes[size][0]} x "
                    f"{max_sizes[size][1]}"
                )


def resources(args):
    from resources import generators
    from resources.resource_map import resource_generator
    from resources.types.resource_object import ResourceObject
    from wafshim import Node, Task

    project = _load_project(args.project)
    platform = args.platform
    os.chdir(project["project_dir"])
    build_dir = project["build_dir"]
    out_dir = os.path.join(build_dir, platform)
    reso_dir = os.path.join(out_dir, "resources")
    is_package = project["type"] == "package"

    definitions = _resource_definitions(project, platform)
    bld = _Bld(
        project["project_dir"],
        build_dir,
        platform,
        _default_breakpoint(project, platform),
    )
    if project["type"] == "moddable" and os.path.exists(_mod_path(project, platform)):
        with open(_mod_path(project, platform), "rb") as f:
            error = pebble_project.undeclared_moddable_health_error(
                project["info"], f.read()
            )
        if error:
            raise ProjectError(error)

    # One resource object per resource, named after the file package.json
    # declares (not the platform's variant of it): that is how a package's
    # users find the resources it ships.
    declared = {}
    for r in project["resources"]:
        for suffix in ("", "_WHITE", "_BLACK"):
            declared[r["name"] + suffix] = r.get("file", "")
    own_resos = []
    own_data = {}
    files = {}
    for d in definitions:
        source = d.sources[0]
        rel = declared.get(d.name) or os.path.basename(source)
        out = os.path.join(reso_dir, f"{rel}.{d.name}.reso")
        os.makedirs(os.path.dirname(out), exist_ok=True)
        task = Task(bld, [Node(source)], [Node(out)], path=bld.path)
        obj = resource_generator.generate_object(task, d)
        obj.dump(Node(out))
        own_data[d.name] = obj.data
        own_resos.append((f"{platform}/{rel}.{d.name}.reso", out))
        files[d.name] = source

    lib_resos = _package_resources(project, platform)
    clash = sorted(set(lib_resos) & set(files))
    if clash:
        raise ProjectError(
            f"Duplicate resource IDs are not permitted: package resource {clash[0]} uses the "
            "same resource ID as another resource in this project."
        )
    files.update(lib_resos)

    reso_paths = [path for _, path in own_resos] + list(lib_resos.values())
    # What every pack of a flexible binary has after the project's own and
    # those of its packages, which a pack has for its kind of display.
    lib_kinds = _package_resource_kinds(project, platform)
    shared_resos = []
    published_media = project["published_media"]
    id_mapping = None
    if published_media and not is_package:
        _check_published_media(project, platform, files)
        # The timeline lookup table is the first resource, and has to know
        # the IDs of the others.
        names = ["TIMELINE_LUT"] + [
            ResourceObject.load(p).definition.name for p in reso_paths
        ]
        id_mapping = {name: i for i, name in enumerate(names, start=1)}
        lut = os.path.join(out_dir, "timeline_resource_table.reso")
        _timeline_table(project, platform, id_mapping, lut)
        reso_paths.append(lut)
        shared_resos.append(lut)
        layouts = {
            "resources": {"app://images/" + m["name"]: m["id"] for m in published_media}
        }
        _write_if_changed(
            os.path.join(out_dir, "layouts.json"), json.dumps(layouts, indent=8)
        )

    ball = os.path.join(out_dir, "resources.resball")
    generators.build_resource_ball(
        reso_paths, Node(ball), resource_id_mapping=id_mapping
    )

    header = os.path.join(out_dir, "src", "resource_ids.auto.h")
    definitions_c = os.path.join(out_dir, "src", "resource_ids.auto.c")
    os.makedirs(os.path.dirname(header), exist_ok=True)
    for path, build in (
        (
            header,
            lambda p: generators.build_resource_id_header(
                ball,
                p,
                use_extern=is_package,
                use_define=not is_package,
                published_media=published_media,
            ),
        ),
        (
            definitions_c,
            lambda p: generators.build_resource_id_definitions(
                ball, p, published_media=published_media
            ),
        ),
    ):
        build(path + ".tmp")
        with open(path + ".tmp") as f:
            _write_if_changed(path, f.read())
        os.remove(path + ".tmp")

    if is_package:
        # A package brings what a resource is for each kind and size of
        # display beside the one for every display, where it is another than
        # such a display gets without it: an app has it in the pack for
        # that display.
        kinds_dir = os.path.join(out_dir, "kinds")
        shutil.rmtree(kinds_dir, ignore_errors=True)
        kinds = {}
        missing = set()
        for variant in _resource_variants(platform):
            marked = variant != _EVERY_DISPLAY
            sizes = _resource_breakpoints(project, platform)
            for size in ([(0, 0)] if marked else []) + sizes:
                kind_bld = _Bld(
                    project["project_dir"], build_dir, platform, size, variant
                )
                kind = _resource_definitions(project, platform, size, variant)
                missing |= {d.name for d in kind} ^ set(own_data)
                for d in kind:
                    if d.name not in own_data:
                        continue
                    rel = declared.get(d.name) or os.path.basename(d.sources[0])
                    rel = os.path.join(_kind_dir(size, variant), f"{rel}.{d.name}.reso")
                    out = os.path.join(kinds_dir, rel)
                    task = Task(
                        kind_bld, [Node(d.sources[0])], [Node(out)], path=kind_bld.path
                    )
                    obj = resource_generator.generate_object(task, d)
                    has = kinds.setdefault(d.name, [])
                    if obj.data == _chosen_pack(has, size, own_data[d.name], variant):
                        continue
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    obj.dump(Node(out))
                    has.append((size, obj.data, variant))
                    own_resos.append((f"{platform}/{rel}", out))
        if missing:
            _warn(
                f"{', '.join(sorted(missing))}: not a resource of every display "
                f"{platform} is for. An app has one set of resource IDs, so it gets "
                "a package's resources as the smallest rectangular black and white "
                "display has them: give the resource a file for each display in "
                "place of its targetPlatforms"
            )
        _write_if_changed(
            os.path.join(out_dir, "package_resources.json"),
            json.dumps(own_resos, indent=2),
        )
    else:
        default_pack = os.path.join(out_dir, "app_resources.pbpack")
        crcs = [generators.build_pbpack(ball, default_pack)]

        # A flexible binary also gets a pack for each larger display its
        # resource files have variants for. Every pack has the same
        # resources under the same IDs, so the binary works with any.
        packs_dir = os.path.join(out_dir, "packs")
        shutil.rmtree(packs_dir, ignore_errors=True)
        packs = []
        default_sources = [d.sources for d in definitions] + list(lib_resos.values())
        # What is built so far, as _chosen_pack takes it: of the packs for
        # every display the files they are made of, and of all of them their
        # CRC, to leave out a pack for a kind of display that is no other
        # than what such a display gets without it.
        built, built_crcs = [], []
        breakpoints = _resource_breakpoints(project, platform)
        for variant in _resource_variants(platform):
            marked = variant != _EVERY_DISPLAY
            for breakpoint_size in ([(0, 0)] if marked else []) + breakpoints:
                pack_definitions = _resource_definitions(
                    project, platform, breakpoint_size, variant
                )
                if [d.name for d in pack_definitions] != [d.name for d in definitions]:
                    differing = sorted(
                        {d.name for d in pack_definitions}
                        ^ {d.name for d in definitions}
                    )
                    raise ProjectError(
                        f"{', '.join(differing) or 'The resources'}: not the same in "
                        f"{platform} as {_resource_platform(platform, variant)} for "
                        f"displays of at least {breakpoint_size[0]} x "
                        f"{breakpoint_size[1]} as for the others. One binary has one "
                        "set of resource IDs, so a resource is for every display it "
                        "runs on: give it a file for each (as in icon~color.png) in "
                        "place of its targetPlatforms, or narrow the project's "
                        "targetPlatforms down to the displays it is for"
                    )
                # The same files as the pack such a display gets without this
                # one: no pack of its own.
                lib_pack_resos = _package_resources_for(
                    lib_resos, lib_kinds, breakpoint_size, variant
                )
                sources = [d.sources for d in pack_definitions] + lib_pack_resos
                if not marked:
                    if sources == _chosen_pack(built, breakpoint_size, default_sources):
                        continue
                    built.append((breakpoint_size, sources))
                if published_media:
                    pack_files = {d.name: d.sources[0] for d in pack_definitions}
                    _check_published_media(project, platform, {**files, **pack_files})

                name = _pack_name(breakpoint_size, variant)
                pack_bld = _Bld(
                    project["project_dir"],
                    build_dir,
                    platform,
                    breakpoint_size,
                    variant,
                )
                pack_reso_dir = os.path.join(packs_dir, os.path.splitext(name)[0])
                pack_resos = []
                for d in pack_definitions:
                    source = d.sources[0]
                    rel = declared.get(d.name) or os.path.basename(source)
                    out = os.path.join(pack_reso_dir, f"{rel}.{d.name}.reso")
                    os.makedirs(os.path.dirname(out), exist_ok=True)
                    task = Task(
                        pack_bld, [Node(source)], [Node(out)], path=pack_bld.path
                    )
                    resource_generator.generate_object(task, d).dump(Node(out))
                    pack_resos.append(out)
                pack_ball = os.path.join(pack_reso_dir, "resources.resball")
                generators.build_resource_ball(
                    pack_resos + lib_pack_resos + shared_resos,
                    Node(pack_ball),
                    resource_id_mapping=id_mapping,
                )
                pack_path = os.path.join(packs_dir, name)
                crc = generators.build_pbpack(pack_ball, pack_path)
                if marked and crc == _chosen_pack(
                    built_crcs, breakpoint_size, crcs[0], variant
                ):
                    os.remove(pack_path)
                    continue
                built_crcs.append((breakpoint_size, crc, variant))
                crcs.append(crc)
                pack = {
                    "name": name,
                    "file": pack_path,
                    "minWidth": breakpoint_size[0],
                    "minHeight": breakpoint_size[1],
                }
                if variant[0]:
                    pack["shape"] = "round"
                if variant[1]:
                    pack["color"] = True
                packs.append(pack)

        if project["platforms"][platform].get("flexible"):
            # What the binary knows its packs by. Never 0, which is what a
            # pack of no set has.
            set_id = zlib.crc32(struct.pack(f"<{len(crcs)}L", *crcs)) or 1
            for path in [default_pack] + [pack["file"] for pack in packs]:
                generators.set_pbpack_set_id(path, set_id)
        _write_if_changed(
            os.path.join(out_dir, "resource_packs.json"), json.dumps(packs, indent=2)
        )


# --- binaries -----------------------------------------------------------------


def binary(args):
    """The image the watch loads, out of a linked app or worker."""
    import inject_metadata
    from binutils import size
    from memory_reports import (
        app_appstore_resource_memory_error,
        app_memory_report,
        app_resource_memory_error,
    )

    os.environ["CROSS_COMPILE"] = args.cross_compile
    project = _load_project(args.project)
    platform = project["platforms"][args.platform]
    symbols = inject_metadata.elf_symbol_names(args.elf)
    error = pebble_project.undeclared_health_error(
        project["info"], symbols
    ) or pebble_project.undeclared_bluetooth_error(project["info"], symbols)
    if error:
        raise ProjectError(error)
    if args.sources_list:
        with open(args.sources_list) as f:
            sources = [s for s in f.read().split(";") if s.endswith(".c")]
        texts = []
        for s in sources:
            with open(s, errors="replace") as f:
                texts.append((os.path.basename(s), f.read()))
        warning = pebble_project.undeclared_microphone_warning(project["info"], texts)
        if warning:
            _warn(warning)

    raw = os.path.splitext(args.output)[0] + ".raw.bin"
    subprocess.check_call(
        [
            args.objcopy,
            "-S",
            *(arg for name in inject_metadata.REMOVED_SECTIONS for arg in ("-R", name)),
            "-O",
            "binary",
            args.elf,
            raw,
        ]
    )
    shutil.copyfile(raw, args.output)
    with open(args.timestamp) as f:
        timestamp = int(os.environ.get("SOURCE_DATE_EPOCH") or f.read())
    inject_metadata.inject_metadata(
        args.output,
        args.elf,
        args.resources,
        timestamp,
        allow_js=args.has_js,
        has_worker=args.has_worker,
        max_binary_size=platform["max_app_binary_size"],
        relocations=ABI_BUILDS[platform["abi"]]["relocations"],
        relative=ABI_BUILDS[platform["abi"]]["relative"],
    )

    ram = sum(size(args.elf))
    if args.kind == "worker":
        print(
            *app_memory_report(
                args.platform,
                "worker",
                ram,
                platform["max_worker_memory_size"],
                platform["max_worker_memory_size"] - ram,
            )[1:]
        )
        return
    res = os.stat(args.resources).st_size
    if res > platform["max_resources_size"]:
        print(
            app_resource_memory_error(
                args.platform, res, platform["max_resources_size"]
            )[1],
            file=sys.stderr,
        )
        sys.exit(1)
    if res > platform["max_resources_size_appstore"]:
        _warn(
            app_appstore_resource_memory_error(
                args.platform, res, platform["max_resources_size_appstore"]
            )[1]
        )
    print(
        *app_memory_report(
            args.platform,
            "app",
            ram,
            platform["max_app_memory_size"],
            platform["max_app_memory_size"] - ram,
            res,
            platform["max_resources_size_appstore"],
        )[1:]
    )


# --- JavaScript ---------------------------------------------------------------


def js(args):
    """PebbleKit JS: merged into one file with webpack, or copied as is."""
    project = _load_project(args.project)
    project_dir = project["project_dir"]
    build_dir = project["build_dir"]
    sources = [os.path.abspath(s) for s in args.sources]

    if not project["info"].get("enableMultiJS", False):
        for source in sources:
            src_root = os.path.join(project_dir, "src")
            rel = os.path.relpath(
                source,
                src_root if source.startswith(src_root + os.sep) else project_dir,
            )
            target = os.path.join(build_dir, rel)
            os.makedirs(os.path.dirname(target), exist_ok=True)
            shutil.copyfile(source, target)
        return

    entry = os.path.abspath(args.entry)
    if entry not in sources:
        raise ProjectError(
            f"The JS entry file, {os.path.relpath(entry, project_dir)}, is not one of the JS "
            "sources: name the file run when the app launches with pebble_js(ENTRY ...)"
        )
    webpack_dir = os.path.join(SDK_TOOLS, "webpack")
    with open(os.path.join(webpack_dir, "webpack-config.js.pytemplate")) as f:
        config_template = f.read()

    output = os.path.abspath(args.output)
    aliases = {
        lib["name"]: os.path.join(lib["path"], "js")
        for lib in project["libraries"]
        if "pebble" in lib
    }
    aliases["app_package.json"] = os.path.join(project_dir, "package.json")
    values = {
        "IS_SANDBOX": False,
        # _pkjs_shared_additions.js has to come first.
        "ENTRY_FILENAMES": ["_pkjs_shared_additions.js", entry],
        "OUTPUT_PATH": os.path.dirname(output),
        "OUTPUT_FILENAME": os.path.basename(output),
        "RESOLVE_ROOTS": [
            os.path.join(SDK_COMMON, "include"),
            webpack_dir,
            args.node_modules,
            os.path.join(build_dir, "js"),
        ],
        "RESOLVE_ALIASES": aliases,
        "SOURCE_MAP_CONFIG": {"sourceMapFilename": os.path.basename(output) + ".map"},
    }
    config = os.path.join(build_dir, "webpack", "webpack.config.js")
    os.makedirs(os.path.dirname(config), exist_ok=True)
    with open(config, "w") as f:
        f.write(
            Template(config_template).substitute(
                {k: json.dumps(v, separators=(",\n", ": ")) for k, v in values.items()}
            )
        )

    env = dict(os.environ, NODE_PATH=args.node_modules)
    result = subprocess.run(
        [
            args.node,
            os.path.join(args.node_modules, ".bin", "webpack"),
            "--config",
            config,
        ],
        cwd=project_dir,
        env=env,
        capture_output=True,
        text=True,
        check=False,
    )
    if result.returncode:
        sys.stderr.write(result.stdout + result.stderr)
        raise ProjectError("JS bundling failed")

    # Keep the user's directory layout out of the source map shipped in the pbw.
    source_map = output + ".map"
    with open(source_map) as f:
        content = json.load(f)

    def clean(path):
        if not os.path.isabs(path):
            return path
        if path.startswith(project_dir + os.sep):
            return os.path.relpath(path, project_dir)
        return os.path.basename(path)

    content["sources"] = [clean(s) for s in content.get("sources", [])]
    with open(source_map, "w") as f:
        json.dump(content, f, separators=(",", ":"))


# --- bundles ------------------------------------------------------------------


def bundle(args):
    """The pbw, or the app bundle (.pbb) of a flexible project."""
    import mkbundle

    project = _load_project(args.project)
    with open(args.manifest) as f:
        manifest = json.load(f)
    with open(args.timestamp) as f:
        timestamp = int(os.environ.get("SOURCE_DATE_EPOCH") or f.read())

    if manifest["js"] and project["type"] != "plugin":
        warning = pebble_project.no_permissions_warning(project["info"])
        if warning:
            _warn(warning)

    binaries = []
    for platform, files in manifest["platforms"].items():
        pinfo = project["platforms"][platform]
        layouts = os.path.join(project["build_dir"], platform, "layouts.json")
        with open(
            os.path.join(project["build_dir"], platform, "resource_packs.json")
        ) as f:
            resource_packs = json.load(f)
        binaries.append(
            {
                "watchapp": files["app"],
                "worker_bin": files.get("worker"),
                "resources": files["resources"],
                "resource_packs": resource_packs,
                "layouts": layouts if os.path.exists(layouts) else None,
                "sdk_version": dict(zip(("major", "minor"), pinfo["sdk_version"])),
                "subfolder": pinfo["bundle_dir"],
                "platform": bundle_description(
                    platform,
                    project["info"].get("appMemory"),
                    project["info"].get("maxDisplay"),
                ),
            }
        )

    # The same binaries compiled for the other ABIs, each with the resources
    # of the one it is compiled from.
    for abi, builds in project.get("abi_builds", {}).items():
        nested_dir = os.path.join(project["build_dir"], "abi", abi)
        nested = _load_project(os.path.join(nested_dir, "pebble", "project.json"))
        for build in builds:
            first = _for_abi(build, ABIS[0])
            pinfo = nested["platforms"][build]
            worker = os.path.join(nested_dir, build, "pebble-worker.bin")
            binaries.append(
                {
                    "watchapp": os.path.join(nested_dir, build, "pebble-app.bin"),
                    "worker_bin": worker
                    if manifest["platforms"][first].get("worker")
                    else None,
                    "resources": None,
                    "resources_directory": project["platforms"][first]["bundle_dir"],
                    "sdk_version": dict(zip(("major", "minor"), pinfo["sdk_version"])),
                    "subfolder": pinfo["bundle_dir"],
                    "platform": bundle_description(
                        build,
                        project["info"].get("appMemory"),
                        project["info"].get("maxDisplay"),
                    ),
                }
            )

    project_dir = project["project_dir"]
    mkbundle.make_watchapp_bundle(
        timestamp=timestamp,
        appinfo=os.path.join(project["build_dir"], "appinfo.json"),
        binaries=binaries,
        js=manifest["js"],
        outfile=args.output,
        named_files={
            p: os.path.join(project_dir, p)
            for p in pebble_project.bundled_file_paths(project["info"])
        },
        # A flexible project builds an app bundle.
        index=bool(project["info"].get("flexible")),
    )


def package(args):
    """The dist.zip a Pebble package is published with."""
    from pebble_package import LibraryPackage

    project = _load_project(args.project)
    project_dir = project["project_dir"]
    build_dir = project["build_dir"]
    name = project["name"]

    includes = {}
    include_root = os.path.join(project_dir, "include")
    for header in args.headers:
        header = os.path.abspath(header)
        base = include_root if header.startswith(include_root + os.sep) else project_dir
        includes[os.path.join(name, os.path.relpath(header, base))] = header
    includes[os.path.join(name, "message_keys.auto.h")] = os.path.join(
        build_dir, "include", "message_keys.auto.h"
    )

    scope, _, base_name = name.rpartition("/")
    binaries = {}
    resources = {}
    for platform in project["platforms"]:
        includes[os.path.join(name, platform, "src", "resource_ids.auto.h")] = (
            os.path.join(build_dir, platform, "src", "resource_ids.auto.h")
        )
        archive = os.path.join(platform, scope, f"lib{base_name}.a")
        binaries[archive] = os.path.join(build_dir, archive)
        with open(os.path.join(build_dir, platform, "package_resources.json")) as f:
            resources.update(dict(json.load(f)))

    # The archives for the other ABIs. Their resources are those of the
    # build each is compiled from.
    for abi, builds in project.get("abi_builds", {}).items():
        nested_dir = os.path.join(build_dir, "abi", abi)
        for build in builds:
            includes[os.path.join(name, build, "src", "resource_ids.auto.h")] = (
                os.path.join(nested_dir, build, "src", "resource_ids.auto.h")
            )
            archive = os.path.join(build, scope, f"lib{base_name}.a")
            binaries[archive] = os.path.join(nested_dir, archive)

    js_root = os.path.join(project_dir, "src", "js")
    js_files = {}
    for source in args.js:
        source = os.path.abspath(source)
        base = js_root if source.startswith(js_root + os.sep) else project_dir
        js_files[os.path.relpath(source, base)] = source

    if os.path.exists(args.output):
        os.remove(args.output)
    package = LibraryPackage(args.output)
    package.add_files(
        includes=includes, binaries=binaries, resources=resources, js=js_files
    )
    package.pack()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("configure")
    p.add_argument("--sdk", required=True)
    p.add_argument("--project-dir", required=True)
    p.add_argument("--build-dir", required=True)

    def names(s):
        return [x for x in s.replace(",", ";").split(";") if x]

    p.add_argument("--platforms", type=names)
    p.add_argument("--abi")
    p.add_argument("--abis", type=names)
    p.add_argument("--timestamp", type=int)
    p.set_defaults(func=configure)

    p = sub.add_parser("resources")
    p.add_argument("--project", required=True)
    p.add_argument("--platform", required=True)
    p.set_defaults(func=resources)

    p = sub.add_parser("binary")
    p.add_argument("--project", required=True)
    p.add_argument("--platform", required=True)
    p.add_argument("--kind", choices=("app", "worker"), required=True)
    p.add_argument("--elf", required=True)
    p.add_argument("--resources")
    p.add_argument("--output", required=True)
    p.add_argument("--timestamp", required=True)
    p.add_argument("--has-js", action="store_true")
    p.add_argument("--has-worker", action="store_true")
    p.add_argument("--sources-list")
    p.add_argument("--objcopy", required=True)
    p.add_argument("--cross-compile", required=True)
    p.set_defaults(func=binary)

    p = sub.add_parser("js")
    p.add_argument("--project", required=True)
    p.add_argument("--entry")
    p.add_argument("--output")
    p.add_argument("--node", default="node")
    p.add_argument("--node-modules")
    p.add_argument("sources", nargs="*")
    p.set_defaults(func=js)

    p = sub.add_parser("bundle")
    p.add_argument("--project", required=True)
    p.add_argument("--manifest", required=True)
    p.add_argument("--timestamp", required=True)
    p.add_argument("--output", required=True)
    p.set_defaults(func=bundle)

    p = sub.add_parser("package")
    p.add_argument("--project", required=True)
    p.add_argument("--output", required=True)
    p.add_argument("--headers", nargs="*", default=[])
    p.add_argument("--js", nargs="*", default=[])
    p.set_defaults(func=package)

    args = parser.parse_args()
    try:
        args.func(args)
    except (ProjectError, RuntimeError) as e:
        sys.exit(f"error: {e}")


if __name__ == "__main__":
    main()
