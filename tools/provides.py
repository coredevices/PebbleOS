# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""What the repositories of a workspace give a build.

A repository says what it brings in the ``build`` section of its
``pbl.yml``, every path relative to it:

    build:
      boards:
        root: boards                # <board>/ directories
      dt:
        root: dts                   # devicetree files to include
        include: include            # headers the devicetrees include
        bindings: dts/bindings      # bindings, with vendor-prefixes.txt
        binding-patches: dts/patches
        map: [drivers, soc]         # where *.dtmap.yaml and *.regs.yaml are
      drivers:
        classes: [drivers]          # where *.class.yaml are

PebbleOS says so like any other. The others are the modules of the
workspace that are always fetched, as they have to be there before a build
is configured, and the workspace itself when it is an application's.
"""

from dataclasses import dataclass, field
from pathlib import Path

import yaml

MANIFEST_NAME = "pbl.yml"
MODULES_DIR = "deps"
PEBBLEOS = "pebbleos"

# What a PebbleOS tree without the section brings, as the ones tests make up
_PEBBLEOS_LAYOUT = {
    "boards": {"root": "boards"},
    "dt": {
        "root": "dts",
        "include": "include",
        "bindings": "dts/bindings",
        "binding-patches": "modules/devicetree/patches",
        "map": ["drivers", "kernel", "soc"],
    },
    "drivers": {"classes": ["drivers", "kernel", "soc"]},
}


class ProvidesError(Exception):
    pass


@dataclass(frozen=True)
class Provider:
    """A repository, and the directories of what it brings."""

    root: Path
    boards: list = field(default_factory=list)
    dt_roots: list = field(default_factory=list)
    dt_include: list = field(default_factory=list)
    bindings: list = field(default_factory=list)
    binding_patches: list = field(default_factory=list)
    dt_map: list = field(default_factory=list)
    classes: list = field(default_factory=list)


def _manifest(root):
    path = Path(root) / MANIFEST_NAME
    if not path.is_file():
        return None
    with open(path) as f:
        data = yaml.safe_load(f) or {}
    if not isinstance(data, dict):
        raise ProvidesError(f"invalid {path}: expected a mapping")
    return data


def _paths(root, section, key, where):
    value = (section or {}).get(key, [])
    if isinstance(value, str):
        value = [value]
    if not isinstance(value, list) or not all(isinstance(v, str) for v in value):
        raise ProvidesError(f"invalid {where}: {key} is a path or a list of paths")
    return [(Path(root) / v).resolve() for v in value]


def _provider(root, build):
    where = Path(root) / MANIFEST_NAME
    if not isinstance(build, dict):
        raise ProvidesError(f"invalid {where}: build must be a mapping")
    # The section also tells pbl where builds go
    unknown = set(build) - {"boards", "dt", "drivers", "dir", "test-dir"}
    if unknown:
        raise ProvidesError(f"invalid {where}: no build.{min(unknown)}")
    boards, dt, drivers = build.get("boards"), build.get("dt"), build.get("drivers")
    return Provider(
        Path(root).resolve(),
        boards=_paths(root, boards, "root", where),
        dt_roots=_paths(root, dt, "root", where),
        dt_include=_paths(root, dt, "include", where),
        bindings=_paths(root, dt, "bindings", where),
        binding_patches=_paths(root, dt, "binding-patches", where),
        dt_map=_paths(root, dt, "map", where),
        classes=_paths(root, drivers, "classes", where),
    )


def workspace_of(srcdir, appdir=None):
    """The workspace the application is in: the nearest directory with a
    manifest at or above it, PebbleOS without one."""
    path = Path(appdir if appdir is not None else srcdir).resolve()
    for directory in (path, *path.parents):
        if (directory / MANIFEST_NAME).is_file():
            return directory
    return Path(srcdir).resolve()


def providers(srcdir, appdir=None):
    """The repositories bringing something to a build of the application in
    ``appdir`` with the PebbleOS in ``srcdir``, PebbleOS first."""
    srcdir = Path(srcdir).resolve()
    data = _manifest(srcdir) or {}
    build = data.get("build") or {}
    if not {"boards", "dt", "drivers"} & set(build):
        build = _PEBBLEOS_LAYOUT
    found = [_provider(srcdir, build)]

    workspace = workspace_of(srcdir, appdir)
    manifests = [data]
    if workspace != srcdir:
        manifests.append(_manifest(workspace) or {})
    for manifest in manifests:
        for module in (manifest.get("manifest") or {}).get("modules", []) or []:
            if module.get("fetch") != "always" or module.get("name") == PEBBLEOS:
                continue
            root = workspace / MODULES_DIR / module["name"]
            build = (_manifest(root) or {}).get("build")
            if build is not None:
                found.append(_provider(root, build))
    if workspace != srcdir and "build" in manifests[-1]:
        found.append(_provider(workspace, manifests[-1]["build"]))
    return found


def collect(srcdir, appdir, attribute):
    """The directories of one kind every provider brings, in order."""
    paths = []
    for provider in providers(srcdir, appdir):
        paths += [p for p in getattr(provider, attribute) if p not in paths]
    return paths
