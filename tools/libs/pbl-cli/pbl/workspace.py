# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The workspace the CLI is operating on.

The workspace is the repository found by walking up from the current
directory looking for ``pbl.yml``: PebbleOS itself, or an application
built on it. That file carries the directory layout, the extension
commands and the manifest of the workspace's modules. Nothing about the
workspace is baked into the CLI itself.

An application lists PebbleOS in its manifest, as the module ``pebbleos``.
That is all the CLI knows of modules: it fetches PebbleOS when it is not
there yet, and PebbleOS manages the rest, itself included from then on.
"""

import importlib.util
import os
import sys
from dataclasses import dataclass

import yaml

WORKSPACE_FILE = "pbl.yml"
#: The module that is PebbleOS, in the workspace of an application.
PEBBLEOS = "pebbleos"
#: Where the modules are checked out.
MODULES_DIR = "deps"


class WorkspaceError(Exception):
    pass


@dataclass(frozen=True)
class ExtensionSpec:
    """An out-of-tree command declared in ``pbl.yml``."""

    name: str
    help: str
    path: str
    class_name: str

    def load(self):
        """Import the extension's file and instantiate its command class."""
        module_name = "pbl.commands.ext." + self.name.replace("-", "_")
        spec = importlib.util.spec_from_file_location(module_name, self.path)
        if spec is None or spec.loader is None:
            raise WorkspaceError(f"cannot load extension command from {self.path}")
        module = importlib.util.module_from_spec(spec)
        sys.modules[module_name] = module
        try:
            spec.loader.exec_module(module)
        except Exception as e:
            raise WorkspaceError(f"failed to load {self.path}: {e}") from e

        cls = getattr(module, self.class_name, None)
        if cls is None:
            raise WorkspaceError(
                f"{self.path} does not define a class named {self.class_name}"
            )
        return cls()


class Workspace:
    def __init__(self, root, data):
        #: The repository ``pbl.yml`` is in.
        self.root = root
        self._data = data or {}

    @property
    def pebbleos(self):
        """The manifest's entry for PebbleOS, a mapping with its ``url`` and
        ``revision``: None in the workspace of PebbleOS itself."""
        modules = self._section("manifest").get("modules", []) or []
        if not isinstance(modules, list):
            raise WorkspaceError(f"invalid {WORKSPACE_FILE}: modules must be a list")
        for module in modules:
            if isinstance(module, dict) and module.get("name") == PEBBLEOS:
                return module
        return None

    @property
    def is_application(self):
        """Whether the workspace is an application's, not PebbleOS itself."""
        return self.pebbleos is not None

    @property
    def topdir(self):
        """The PebbleOS checkout: the workspace itself, or its module."""
        if self.is_application:
            return os.path.join(self.root, MODULES_DIR, PEBBLEOS)
        return self.root

    # --- discovery --------------------------------------------------------

    @classmethod
    def find(cls, start=None):
        """Walk up from ``start`` (default: the current directory) looking
        for the workspace file."""
        path = os.path.abspath(start or os.getcwd())
        while True:
            candidate = os.path.join(path, WORKSPACE_FILE)
            if os.path.isfile(candidate):
                return cls(path, cls._read(candidate))
            parent = os.path.dirname(path)
            if parent == path:
                raise WorkspaceError(
                    f"not inside a PebbleOS checkout: no {WORKSPACE_FILE} found "
                    "in this directory or any parent"
                )
            path = parent

    @staticmethod
    def _read(path):
        with open(path) as f:
            data = yaml.safe_load(f)
        if data is None:
            return {}
        if not isinstance(data, dict):
            raise WorkspaceError(f"invalid {path}: expected a mapping")
        return data

    # --- layout -----------------------------------------------------------

    def _section(self, name):
        section = self._data.get(name, {})
        if not isinstance(section, dict):
            raise WorkspaceError(f"invalid {WORKSPACE_FILE}: {name} must be a mapping")
        return section

    def path(self, *parts):
        """Absolutize a path of the PebbleOS checkout."""
        return os.path.join(self.topdir, *parts)

    def _dir(self, section, key, env, default):
        value = os.environ.get(env) or self._section(section).get(key, default)
        return os.path.abspath(os.path.join(self.root, value))

    @property
    def build_dir(self):
        return self._dir("build", "dir", "PBL_BUILD_DIR", "build")

    @property
    def test_dir(self):
        return self._dir("build", "test-dir", "PBL_TEST_DIR", "build-test")

    def test_roots(self, kind):
        """The directories of ``kind`` (unit or integration) tests, absolute,
        the checkout's own first."""
        default = {"unit": ["tests/unit"], "integration": ["tests/integration"]}[kind]
        roots = self._pebbleos()._section("tests").get(kind, default)
        if not isinstance(roots, list) or not all(isinstance(r, str) for r in roots):
            raise WorkspaceError(
                f"invalid {WORKSPACE_FILE}: tests.{kind} must be a list"
            )
        return [self.path(root) for root in roots]

    # --- extensions -------------------------------------------------------

    def _pebbleos(self):
        """The workspace PebbleOS is: this one, or the application's module."""
        if not self.is_application:
            return self
        manifest = os.path.join(self.topdir, WORKSPACE_FILE)
        return Workspace(self.topdir, self._read(manifest))

    def extensions(self):
        """The extension commands the workspace declares, then the ones of
        PebbleOS when it is an application's."""
        specs = self._extensions()
        if self.is_application:
            specs += self._pebbleos()._extensions()
        return specs

    def _extensions(self):
        declared = self._data.get("commands", []) or []
        if not isinstance(declared, list):
            raise WorkspaceError(f"invalid {WORKSPACE_FILE}: commands must be a list")

        specs = []
        for entry in declared:
            if not isinstance(entry, dict) or "file" not in entry:
                raise WorkspaceError(
                    f"invalid {WORKSPACE_FILE}: every commands entry needs a file"
                )
            path = os.path.join(self.root, entry["file"])
            for command in entry.get("commands", []) or []:
                try:
                    name = command["name"]
                    class_name = command["class"]
                except (TypeError, KeyError) as e:
                    raise WorkspaceError(
                        f"invalid {WORKSPACE_FILE}: {entry['file']} commands need "
                        "a name and a class"
                    ) from e
                specs.append(
                    ExtensionSpec(
                        name=name,
                        help=command.get("help", f"{name} (extension command)"),
                        path=path,
                        class_name=class_name,
                    )
                )
        return specs

    # --- runtime ----------------------------------------------------------

    def activate(self):
        """Make the checkout's ``tools`` package importable."""
        if self.topdir not in sys.path:
            sys.path.insert(0, self.topdir)
