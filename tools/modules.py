#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The modules of a workspace: repositories fetched on demand.

A workspace is PebbleOS, or an application built on it that keeps PebbleOS
as its ``pebbleos`` module. Its manifest, under ``manifest`` in its
``pbl.yml``, names each module's repository and revision; an application's
modules add to the ones of PebbleOS, and win over the ones of the same
name. The revision is a commit, which pins the module, or, while a change
to the module is being worked out, a ref of its repository such as
``pull/12/head``. Every module is checked out in a directory of its name,
all of them in the ``deps`` directory of the workspace, as a Git repository
of its own that borrows its objects from a per-user cache: every workspace
shares one download.

A build needs the modules its configuration selects: module ``foo`` is
selected by the Kconfig symbol ``MODULE_FOO``. It runs this to check them
out, once Kconfig has run.

A checkout on a branch or with uncommitted changes holds somebody's work:
it is built from as it is, and never moved.
"""

import argparse
import contextlib
import fcntl
import json
import os
import re
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass

import yaml

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST_NAME = "pbl.yml"
MODULES_DIR = "deps"

CACHE_ENV = "PBL_MODULE_CACHE"
# What a checkout of a ref was resolved from, and to.
REF_CONFIG = "pbl.ref"
COMMIT_CONFIG = "pbl.commit"

OK = "ok"
MISSING = "missing"
OUTDATED = "outdated"
LOCAL = "local"

_COMMIT = re.compile(r"[0-9a-f]{40}")
_REF = re.compile(r"[A-Za-z0-9][A-Za-z0-9._/-]*")
_NAME = re.compile(r"[a-z0-9][a-z0-9_]*")


class ModuleError(Exception):
    pass


@dataclass(frozen=True)
class Module:
    name: str
    #: Absolute path of the checkout.
    path: str
    url: str
    revision: str

    @property
    def symbol(self):
        """The Kconfig symbol a build selects the module with."""
        return "CONFIG_MODULE_" + self.name.upper()

    @property
    def pinned(self):
        """Whether the revision is a commit, not a ref that may move."""
        return bool(_COMMIT.fullmatch(self.revision))

    @property
    def label(self):
        return self.revision[:12] if self.pinned else self.revision


def parse(entries, directory, where):
    """The modules ``entries`` of a manifest describes, by name, checked out
    under ``directory``. ``where`` names the manifest in errors."""
    if not isinstance(entries, list):
        raise ModuleError(f"invalid {where}: modules must be a list")
    modules = {}
    for entry in entries:
        try:
            name = entry["name"]
            url = entry["url"]
            revision = entry["revision"]
        except (TypeError, KeyError) as e:
            raise ModuleError(
                f"invalid {where}: every module needs a name, a url and a revision"
            ) from e
        if not isinstance(name, str) or not _NAME.fullmatch(name):
            raise ModuleError(f"invalid {where}: bad module name {name!r}")
        if not isinstance(revision, str) or not _REF.fullmatch(revision):
            raise ModuleError(
                f"invalid {where}: {name}: revision must be a full commit hash or a ref"
            )
        if name in modules:
            raise ModuleError(f"invalid {where}: {name} is listed twice")
        modules[name] = Module(name, os.path.join(directory, name), url, revision)
    return modules


def load(workspace=REPO_ROOT):
    """The modules of the workspace at ``workspace``, by name: the ones of
    PebbleOS, then the ones the workspace adds or replaces when it is an
    application's."""
    directory = os.path.join(workspace, MODULES_DIR)
    roots = [REPO_ROOT]
    if os.path.realpath(workspace) != os.path.realpath(REPO_ROOT):
        roots.append(workspace)
    modules = {}
    for root in roots:
        manifest = os.path.join(root, MANIFEST_NAME)
        try:
            with open(manifest) as f:
                data = yaml.safe_load(f) or {}
        except OSError as e:
            raise ModuleError(f"cannot read {manifest}: {e}") from e
        entries = (data.get("manifest") or {}).get("modules", [])
        modules.update(parse(entries, directory, manifest))
    return modules


def cache_dir():
    path = os.environ.get(CACHE_ENV)
    if path:
        return os.path.abspath(path)
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(
        os.path.expanduser("~"), ".cache"
    )
    return os.path.join(base, "pbl", "modules")


def _git(*args, cwd=None, check=True):
    proc = subprocess.run(
        ["git", *args],
        cwd=cwd,
        capture_output=True,
        text=True,
        check=False,
    )
    if check and proc.returncode:
        raise ModuleError(f"git {' '.join(args)} failed:\n{proc.stderr.strip()}")
    return proc


def head(module):
    """The commit the module is checked out at, None when it is not."""
    # Without its own .git, git would answer for the repository around it.
    if not os.path.exists(os.path.join(module.path, ".git")):
        return None
    proc = _git("rev-parse", "--verify", "-q", "HEAD", cwd=module.path, check=False)
    return proc.stdout.strip() if proc.returncode == 0 else None


def _config(module, key):
    proc = _git("config", "--local", key, cwd=module.path, check=False)
    return proc.stdout.strip() if proc.returncode == 0 else None


def expected(module):
    """The commit the checkout is to be at: the pinned one, or the one its
    ref was last resolved to, None when it never was."""
    if module.pinned:
        return module.revision
    if _config(module, REF_CONFIG) == module.revision:
        return _config(module, COMMIT_CONFIG)
    return None


def modified(module):
    """Whether the checkout has uncommitted changes."""
    return bool(_git("status", "--porcelain", cwd=module.path).stdout.strip())


def _on_branch(module):
    return (
        _git("symbolic-ref", "-q", "HEAD", cwd=module.path, check=False).returncode == 0
    )


def state(module):
    current = head(module)
    if current is None:
        return MISSING
    if current == expected(module):
        return OK
    return LOCAL if _on_branch(module) or modified(module) else OUTDATED


def _has_commit(repo, revision):
    return (
        _git(
            "cat-file", "-e", f"{revision}^{{commit}}", cwd=repo, check=False
        ).returncode
        == 0
    )


def _mirror(module):
    """The cached repository of the module and the commit of its revision,
    which it holds."""
    mirror = os.path.join(cache_dir(), module.name + ".git")
    if not os.path.isdir(mirror):
        os.makedirs(mirror, exist_ok=True)
        _git("init", "-q", "--bare", mirror)

    if module.pinned:
        commit = module.revision
        if not _has_commit(mirror, commit):
            shallow = _git(
                "fetch", "-q", "--depth", "1", module.url, commit,
                cwd=mirror, check=False,
            )  # fmt: skip
            if shallow.returncode or not _has_commit(mirror, commit):
                # Not every server hands out a commit that no ref points at.
                _git("fetch", "-q", module.url, "+refs/*:refs/upstream/*", cwd=mirror)
            if not _has_commit(mirror, commit):
                raise ModuleError(f"{module.name}: {module.url} does not have {commit}")
    else:
        # As given, for refs/..., branches and tags, else under refs/, for
        # the likes of pull/12/head.
        for ref in (module.revision, "refs/" + module.revision):
            fetched = _git(
                "fetch", "-q", "--depth", "1", module.url, ref, cwd=mirror, check=False
            )
            if fetched.returncode == 0:
                break
        else:
            raise ModuleError(
                f"{module.name}: {module.url} has no ref {module.revision}:\n"
                f"{fetched.stderr.strip()}"
            )
        commit = _git("rev-parse", "FETCH_HEAD^{commit}", cwd=mirror).stdout.strip()

    # A ref keeps the commit, which checkouts borrow, from being collected.
    _git("update-ref", f"refs/pbl/{commit}", commit, cwd=mirror)
    return mirror, commit


@contextlib.contextmanager
def _locked(module):
    """One process at a time fetches a module, whichever checkout it is for."""
    os.makedirs(cache_dir(), exist_ok=True)
    with open(os.path.join(cache_dir(), module.name + ".lock"), "w") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        yield


def sync(module, force=False, refresh=False):
    """Check the module out at its revision. Returns whether anything was
    done.

    A checkout holding work is left alone unless ``force``, which discards
    it. A ref is resolved when the checkout was not made from it, and again
    on ``refresh``.
    """
    with _locked(module):
        return _sync(module, force, refresh and not module.pinned)


def _sync(module, force, refresh):
    current = state(module)
    if current == LOCAL and not force:
        return False
    if current == OK and not force and not refresh:
        return False

    mirror, commit = _mirror(module)
    if current == MISSING:
        if os.path.isdir(module.path) and os.listdir(module.path):
            raise ModuleError(
                f"{module.name}: {module.path} is not empty and not a checkout"
            )
        os.makedirs(module.path, exist_ok=True)
        _git("init", "-q", module.path)
        _git("remote", "add", "origin", module.url, cwd=module.path)
        git_dir = _git(
            "rev-parse", "--absolute-git-dir", cwd=module.path
        ).stdout.strip()
        with open(os.path.join(git_dir, "objects", "info", "alternates"), "w") as f:
            f.write(os.path.join(mirror, "objects") + "\n")

    moved = head(module) != commit or (force and modified(module))
    _git("fetch", "-q", "--depth", "1", mirror, commit, cwd=module.path)
    checkout = ["checkout", "-q", "--detach"]
    if force:
        checkout.append("--force")
    _git(*checkout, commit, cwd=module.path)
    if not module.pinned:
        _git("config", "--local", REF_CONFIG, module.revision, cwd=module.path)
        _git("config", "--local", COMMIT_CONFIG, commit, cwd=module.path)
    return moved


def selected(modules, dotconfig):
    """The modules the Kconfig output ``dotconfig`` selects."""
    with open(dotconfig) as f:
        enabled = {line.strip() for line in f}
    return [m for m in modules if f"{m.symbol}=y" in enabled]


def update(modules, force=False, refresh=False):
    """Check the modules out at their revisions, but for the ones holding
    work, unless ``force``. Returns whether any module had to be moved."""
    pending = []
    for module in modules:
        current = state(module)
        if current == LOCAL and not force:
            print(
                f"warning: module {module.name} has local work and is not at "
                f"{module.label}; building from it as it is",
                file=sys.stderr,
            )
        elif current != OK or force or (refresh and not module.pinned):
            pending.append(module)
    for module in pending:
        print(f"Fetching module {module.name} at {module.label}", file=sys.stderr)

    def one(module):
        try:
            return sync(module, force=force, refresh=refresh), None
        except ModuleError as e:
            return False, str(e)

    with ThreadPoolExecutor(max_workers=8) as pool:
        results = list(pool.map(one, pending))
    errors = [error for _, error in results if error]
    if errors:
        raise ModuleError("\n".join(errors))
    return any(moved for moved, _ in results)


def add_arguments(parser):
    parser.add_argument(
        "--workspace",
        metavar="DIR",
        default=REPO_ROOT,
        help="The workspace, when it is an application's (default: PebbleOS)",
    )
    sub = parser.add_subparsers(dest="action", metavar="ACTION", required=True)

    status = sub.add_parser("status", help="Show every module and its state")
    status.add_argument("--json", action="store_true", help="Print it as JSON")

    up = sub.add_parser("update", help="Check modules out at their revisions")
    up.add_argument(
        "names",
        nargs="*",
        metavar="MODULE",
        help="Modules to update (default: the ones checked out)",
    )
    up.add_argument(
        "--all", action="store_true", help="Update every module of the manifest"
    )
    up.add_argument(
        "--config",
        metavar="FILE",
        help="Also update the modules this Kconfig output selects",
    )
    up.add_argument(
        "--build",
        action="store_true",
        help="Run as a step of a build: only the modules named or selected "
        "are updated, refs are not looked up again, and nothing is said of "
        "modules that are up to date",
    )
    up.add_argument(
        "--force",
        action="store_true",
        help="Also move the modules holding local work, discarding uncommitted changes",
    )


def run(args):
    modules = load(args.workspace)
    if args.action == "status":
        return _status(modules, args)

    unknown = [name for name in args.names if name not in modules]
    if unknown:
        raise ModuleError(
            f"no such module: {', '.join(unknown)}; modules: {', '.join(modules)}"
        )
    if args.all:
        chosen = list(modules.values())
    else:
        chosen = [modules[name] for name in args.names]
        if not chosen and not args.build:
            chosen = [m for m in modules.values() if state(m) != MISSING]
        if args.config:
            chosen += [
                m for m in selected(modules.values(), args.config) if m not in chosen
            ]
    if not update(chosen, force=args.force, refresh=not args.build) and not args.build:
        print("modules are up to date")
    return 0


def _status(modules, args):
    rows = []
    for module in modules.values():
        current = state(module)
        rows.append(
            {
                "name": module.name,
                "path": module.path,
                "url": module.url,
                "revision": module.revision,
                "pinned": module.pinned,
                "head": head(module),
                "state": current,
                "modified": current != MISSING and modified(module),
            }
        )
    if args.json:
        print(json.dumps(rows, indent=2))
        return 0

    names = max(len(name) for name in modules)
    labels = max(len(module.label) for module in modules.values())
    for module, row in zip(modules.values(), rows, strict=True):
        current = row["state"] + (", modified" if row["modified"] else "")
        path = os.path.relpath(module.path, args.workspace)
        print(f"{module.name:{names}}  {module.label:{labels}}  {current:18}  {path}")
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    add_arguments(parser)
    try:
        return run(parser.parse_args())
    except ModuleError as e:
        sys.exit(f"error: {e}")


if __name__ == "__main__":
    sys.exit(main())
