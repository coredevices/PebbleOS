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
of its own, holding that one commit. What is fetched is kept in a per-user
cache: every workspace shares one download.

A build needs the modules its configuration selects: module ``foo`` is
selected by the Kconfig symbol ``MODULE_FOO``, which is generated from the
manifest. It runs this to check them out, once Kconfig has run, along with
the modules the manifest says are always fetched.

A build is from the revisions of the manifest, and nothing else: a checkout
on a branch, at another commit with work of its own or with uncommitted
changes stops it, unless the build was configured to allow changes, in
which case it is built from as it is. Work is never discarded, but when
asked to with ``update --force``.

A module is checked out once per revision in the cache, and a workspace
gets a copy of that, a copy-on-write one where the file system has them:
checkouts cost a workspace, or a Git worktree, next to nothing until they
are changed.
"""

import argparse
import contextlib
import fcntl
import json
import os
import re
import shutil
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor
from dataclasses import dataclass

import yaml

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANIFEST_NAME = "pbl.yml"
MODULES_DIR = "deps"

CACHE_ENV = "PBL_MODULE_CACHE"
OFFLINE_ENV = "PBL_MODULES_OFFLINE"
# What a checkout of a ref was resolved from, and to.
REF_CONFIG = "pbl.ref"
COMMIT_CONFIG = "pbl.commit"

OK = "ok"
MISSING = "missing"
#: At another commit, with nothing of its own: it follows the manifest.
OUTDATED = "outdated"
#: At its revision, with uncommitted changes.
MODIFIED = "modified"
#: At another commit, on a branch or with uncommitted changes.
LOCAL = "local"

#: How update() treats a checkout holding changes: stop, build from it as it
#: is, or discard them.
STRICT = "strict"
ALLOW = "allow"
FORCE = "force"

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
    #: Fetched for every build, not for the ones that select it: a module
    #: that takes part in the configuration has to be there before it.
    always: bool = False
    #: Whether builds select it, so whether it has a Kconfig symbol: a module
    #: only tools use has none.
    kconfig: bool = True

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
        fetch = entry.get("fetch", "on-demand")
        if fetch not in ("on-demand", "always"):
            raise ModuleError(
                f"invalid {where}: {name}: fetch is 'on-demand' or 'always'"
            )
        if name in modules:
            raise ModuleError(f"invalid {where}: {name} is listed twice")
        modules[name] = Module(
            name,
            os.path.join(directory, name),
            url,
            revision,
            fetch == "always",
            bool(entry.get("kconfig", True)),
        )
    return modules


def workspace_of(directory):
    """The workspace ``directory`` is in: the nearest directory with a
    manifest at or above it, PebbleOS when there is none."""
    path = os.path.abspath(directory)
    while True:
        if os.path.isfile(os.path.join(path, MANIFEST_NAME)):
            return path
        parent = os.path.dirname(path)
        if parent == path:
            return REPO_ROOT
        path = parent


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


def kconfig_text(modules):
    """The Kconfig symbol of every module builds select: MODULE_<NAME>, with
    no prompt, meaning its sources are needed."""
    lines = ["# Generated from the manifest of the workspace.", ""]
    for module in modules:
        if module.kconfig:
            lines += [f"config {module.symbol.removeprefix('CONFIG_')}", "    bool", ""]
    return "\n".join(lines)


def cache_dir():
    path = os.environ.get(CACHE_ENV)
    if path:
        return os.path.abspath(path)
    base = os.environ.get("XDG_CACHE_HOME") or os.path.join(
        os.path.expanduser("~"), ".cache"
    )
    return os.path.join(base, "pbl", "modules")


def offline():
    return os.environ.get(OFFLINE_ENV, "") not in ("", "0")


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


# What Git says when it could not reach the server, as opposed to being
# told no by it
_UNREACHABLE = re.compile(
    r"unable to access|Could not resolve|Could not connect|Connection (reset|refused|timed out)"
    r"|timed out|RPC failed|early EOF|unexpected disconnect",
    re.IGNORECASE,
)


def _download(*args, cwd):
    """A fetch from the network, tried again when the server could not be
    reached: a build is not to fail over a hiccup."""
    for delay in (2, 10, None):
        proc = _git(*args, cwd=cwd, check=False)
        if (
            proc.returncode == 0
            or delay is None
            or not _UNREACHABLE.search(proc.stderr)
        ):
            return proc
        time.sleep(delay)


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


def modified(module, untracked=True):
    """Whether the checkout has uncommitted changes. Leaving the files Git
    does not know out is much faster on a large tree."""
    args = ["status", "--porcelain"]
    if not untracked:
        args.append("--untracked-files=no")
    return bool(_git(*args, cwd=module.path).stdout.strip())


def _on_branch(module):
    return (
        _git("symbolic-ref", "-q", "HEAD", cwd=module.path, check=False).returncode == 0
    )


def state(module, untracked=True):
    current = head(module)
    if current is None:
        return MISSING
    changed = _on_branch(module) or modified(module, untracked)
    if current == expected(module):
        return MODIFIED if changed else OK
    return LOCAL if changed else OUTDATED


def _has_commit(repo, revision):
    return (
        _git(
            "cat-file", "-e", f"{revision}^{{commit}}", cwd=repo, check=False
        ).returncode
        == 0
    )


def _mirror(module):
    """The cached repository of the module and the commit of its revision,
    which it holds. Only this reaches the network."""
    mirror = os.path.join(cache_dir(), module.name + ".git")
    # A cache may be cleaned behind our back: one that is no longer a
    # repository is started over
    whole = all(
        os.path.exists(os.path.join(mirror, part))
        for part in ("HEAD", "objects", "refs")
    )
    if not whole:
        shutil.rmtree(mirror, ignore_errors=True)
        os.makedirs(mirror, exist_ok=True)
        _git("init", "-q", "--bare", mirror)
        # What it holds is fetched once: nothing is ever to collect it.
        _git("config", "gc.auto", "0", cwd=mirror)

    def online():
        if offline():
            raise ModuleError(
                f"{module.name} at {module.label} is not in the cache, and "
                f"{OFFLINE_ENV} is set: 'modules.py fetch {module.name}' gets "
                "it with a network"
            )

    if module.pinned:
        commit = module.revision
        if not _has_commit(mirror, commit):
            online()
            shallow = _download(
                "fetch", "-q", "--depth", "1", module.url, commit, cwd=mirror
            )
            if shallow.returncode or not _has_commit(mirror, commit):
                # Not every server hands out a commit that no ref points at.
                full = _download(
                    "fetch", "-q", module.url, "+refs/*:refs/upstream/*", cwd=mirror
                )
                if full.returncode:
                    raise ModuleError(
                        f"{module.name}: cannot fetch {module.url}:\n"
                        f"{full.stderr.strip()}"
                    )
            if not _has_commit(mirror, commit):
                raise ModuleError(f"{module.name}: {module.url} does not have {commit}")
    else:
        resolved = os.path.join(mirror, "refs", "pbl-ref", module.revision)
        if offline():
            # What the ref was when it was last looked up
            proc = _git(
                "rev-parse", "-q", "--verify", f"refs/pbl-ref/{module.revision}",
                cwd=mirror, check=False,
            )  # fmt: skip
            if proc.returncode:
                online()
            commit = proc.stdout.strip()
        else:
            # As given, for refs/..., branches and tags, else under refs/, for
            # the likes of pull/12/head.
            for ref in (module.revision, "refs/" + module.revision):
                fetched = _download(
                    "fetch", "-q", "--depth", "1", module.url, ref, cwd=mirror
                )
                if fetched.returncode == 0:
                    break
            else:
                raise ModuleError(
                    f"{module.name}: {module.url} has no ref {module.revision}:\n"
                    f"{fetched.stderr.strip()}"
                )
            commit = _git("rev-parse", "FETCH_HEAD^{commit}", cwd=mirror).stdout.strip()
            del resolved
            _git("update-ref", f"refs/pbl-ref/{module.revision}", commit, cwd=mirror)

    # A ref keeps the commit from being collected.
    _git("update-ref", f"refs/pbl/{commit}", commit, cwd=mirror)
    return mirror, commit


@contextlib.contextmanager
def _locked(module):
    """One process at a time works on a module, whichever workspace it is
    for: what is decided of a checkout is decided with the lock held."""
    os.makedirs(cache_dir(), exist_ok=True)
    with open(os.path.join(cache_dir(), module.name + ".lock"), "w") as f:
        fcntl.flock(f, fcntl.LOCK_EX)
        yield


def _copy_tree(source, destination):
    """Copy a checkout, as a copy-on-write clone where the file system makes
    them: it then takes no room until it is changed."""
    os.makedirs(os.path.dirname(destination), exist_ok=True)
    if sys.platform == "darwin":
        clone = ["cp", "-c", "-R", source, destination]
    else:
        clone = ["cp", "--reflink=auto", "-R", source, destination]
    if subprocess.run(clone, capture_output=True, check=False).returncode:
        shutil.rmtree(destination, ignore_errors=True)
        shutil.copytree(source, destination, symlinks=True)


def _pristine(module, mirror, commit):
    """The checkout of the module at ``commit`` kept in the cache, which the
    ones of the workspaces are copies of."""
    pristine = os.path.join(cache_dir(), "checkouts", module.name, commit)
    if os.path.isdir(pristine):
        # As long as it is whole: a cache may be cleaned behind our back
        if os.path.exists(os.path.join(pristine, ".git", "HEAD")):
            intact = _git(
                "rev-parse", "-q", "--verify", "HEAD", cwd=pristine, check=False
            )
            if intact.returncode == 0 and intact.stdout.strip() == commit:
                return pristine
        shutil.rmtree(pristine, ignore_errors=True)
    # Made aside, so that one cut short is not taken for a checkout
    partial = pristine + ".partial"
    shutil.rmtree(partial, ignore_errors=True)
    os.makedirs(partial)
    _git("init", "-q", partial)
    _git("remote", "add", "origin", module.url, cwd=partial)
    # With its objects: a checkout stands on its own, wherever it is used from
    _git("fetch", "-q", "--depth", "1", mirror, commit, cwd=partial)
    _git("checkout", "-q", "--detach", commit, cwd=partial)
    os.rename(partial, pristine)
    return pristine


def fetch(module):
    """Have the revision of the module in the cache, without checking it out
    anywhere: what working without a network takes."""
    with _locked(module):
        _mirror(module)


def sync(module, policy=STRICT, refresh=False, untracked=True):
    """Check the module out at its revision. Returns whether anything was
    done.

    A checkout holding changes stops a ``STRICT`` sync, is left as it is by
    an ``ALLOW`` one, and loses them to a ``FORCE`` one. A ref is resolved
    when the checkout was not made from it, and again on ``refresh``.
    Without ``untracked``, files Git does not know do not count as changes,
    which is much faster on a large tree.
    """
    with _locked(module):
        return _sync(module, policy, refresh and not module.pinned, untracked)


def _sync(module, policy, refresh, untracked):
    current = state(module, untracked)
    if current in (MODIFIED, LOCAL) and policy == STRICT:
        what = (
            "has uncommitted changes or is on a branch"
            if current == MODIFIED
            else f"is not at {module.label}, and has changes or is on a branch"
        )
        raise ModuleError(
            f"module {module.name} {what}: {module.path}\n"
            "Builds are from the revisions of the manifest. Configure with "
            "-DPBL_MODULES_ALLOW_CHANGES=ON to build from it as it is, or "
            f"discard the changes with 'modules.py update --force {module.name}'."
        )
    if current in (MODIFIED, LOCAL) and policy == ALLOW:
        print(
            f"warning: module {module.name} has changes or is not at "
            f"{module.label}; building from it as it is",
            file=sys.stderr,
        )
        return False
    if current == OK and policy != FORCE and not refresh:
        return False

    if current in (MISSING, OUTDATED):
        print(f"Fetching module {module.name} at {module.label}", file=sys.stderr)
    mirror, commit = _mirror(module)
    if current == MISSING:
        if os.path.isdir(module.path) and os.listdir(module.path):
            raise ModuleError(
                f"{module.name}: {module.path} is not empty and not a checkout"
            )
        if os.path.isdir(module.path):
            os.rmdir(module.path)
        _copy_tree(_pristine(module, mirror, commit), module.path)
        moved = True
    else:
        moved = head(module) != commit or (policy == FORCE and modified(module))
        _git("fetch", "-q", "--depth", "1", mirror, commit, cwd=module.path)
        checkout = ["checkout", "-q", "--detach"]
        if policy == FORCE:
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
    return [m for m in modules if m.kconfig and f"{m.symbol}=y" in enabled]


def update(modules, policy=STRICT, refresh=False, untracked=True):
    """Check the modules out at their revisions, several at a time. Returns
    whether any module had to be moved."""

    def one(module):
        try:
            return sync(module, policy, refresh, untracked), None
        except ModuleError as e:
            return False, str(e)

    with ThreadPoolExecutor(max_workers=8) as pool:
        results = list(pool.map(one, modules))
    errors = [error for _, error in results if error]
    if errors:
        raise ModuleError("\n".join(errors))
    return any(moved for moved, _ in results)


def verify(modules, allow=False):
    """Stop when a module is not as update() left it: a build is not from
    anything else than what it was configured from."""
    errors = []
    for module in modules:
        current = state(module, untracked=False)
        if current == OK or (allow and current in (MODIFIED, LOCAL)):
            continue
        errors.append(
            f"module {module.name} is {current}: {module.path}\n"
            "Configure the build again to fetch it or to be told what to do."
        )
    if errors:
        raise ModuleError("\n".join(errors))


def unselected(modules, roots):
    """The modules builds are to select that no Kconfig file of ``roots``
    selects: listed for nothing, or misnamed."""
    text = []
    for root in roots:
        for directory, dirs, files in os.walk(root):
            dirs[:] = [
                d
                for d in dirs
                if d not in (MODULES_DIR, ".git") and not d.startswith("build")
            ]
            for name in files:
                if name.startswith("Kconfig"):
                    with open(os.path.join(directory, name), errors="replace") as f:
                        text.append(f.read())
    text = "\n".join(text)
    return [
        module
        for module in modules
        if module.kconfig
        and not re.search(rf"\b{module.symbol.removeprefix('CONFIG_')}\b", text)
    ]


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

    def names(action, what):
        action.add_argument("names", nargs="*", metavar="MODULE", help=what)
        action.add_argument(
            "--all", action="store_true", help="Every module of the manifest"
        )

    up = sub.add_parser("update", help="Check modules out at their revisions")
    names(up, "Modules to update (default: the ones checked out)")
    up.add_argument(
        "--config",
        metavar="FILE",
        help="Also update the modules this Kconfig output selects",
    )
    up.add_argument(
        "--build",
        action="store_true",
        help="Run as a step of a build: only the modules named, selected or "
        "always fetched are updated, refs are not looked up again, and "
        "nothing is said of modules that are up to date",
    )
    up.add_argument(
        "--allow-changes",
        action="store_true",
        help="Leave the modules holding changes as they are, where they "
        "would stop the update",
    )
    up.add_argument(
        "--force",
        action="store_true",
        help="Discard the changes of the modules holding some",
    )

    get = sub.add_parser(
        "fetch",
        help="Have modules in the cache without checking them out, for "
        "working without a network",
    )
    names(get, "Modules to fetch")

    check = sub.add_parser(
        "verify", help="Stop when a module a build selects is not at its revision"
    )
    check.add_argument("--config", metavar="FILE", required=True)
    check.add_argument("--allow-changes", action="store_true")

    kconfig = sub.add_parser("kconfig", help="Write the Kconfig symbols of the modules")
    kconfig.add_argument("--output", metavar="FILE", required=True)

    sub.add_parser(
        "check", help="Check that every module builds select is selected somewhere"
    )


def _chosen(modules, args):
    unknown = [name for name in args.names if name not in modules]
    if unknown:
        raise ModuleError(
            f"no such module: {', '.join(unknown)}; modules: {', '.join(modules)}"
        )
    if args.all:
        return list(modules.values())
    return [modules[name] for name in args.names]


def run(args):
    modules = load(args.workspace)
    if args.action == "status":
        return _status(modules, args)

    if args.action == "kconfig":
        text = kconfig_text(modules.values())
        try:
            with open(args.output) as f:
                if f.read() == text:
                    return 0
        except OSError:
            pass
        os.makedirs(os.path.dirname(os.path.abspath(args.output)), exist_ok=True)
        with open(args.output, "w") as f:
            f.write(text)
        return 0

    if args.action == "check":
        roots = {REPO_ROOT, os.path.abspath(args.workspace)}
        missing = unselected(modules.values(), roots)
        if missing:
            raise ModuleError(
                "no Kconfig selects: "
                + ", ".join(m.symbol.removeprefix("CONFIG_") for m in missing)
                + "; select them, or give the modules 'kconfig: false'"
            )
        return 0

    if args.action == "verify":
        chosen = selected(modules.values(), args.config)
        chosen += [m for m in modules.values() if m.always and m not in chosen]
        verify(chosen, args.allow_changes)
        return 0

    if args.action == "fetch":
        chosen = _chosen(modules, args)
        if not chosen:
            raise ModuleError("name the modules to fetch, or give --all")
        for module in chosen:
            print(f"Fetching module {module.name} at {module.label}", file=sys.stderr)
        with ThreadPoolExecutor(max_workers=8) as pool:
            list(pool.map(fetch, chosen))
        return 0

    chosen = _chosen(modules, args)
    if not chosen and not args.build and not args.all:
        chosen = [m for m in modules.values() if state(m) != MISSING]
    if args.config:
        chosen += [
            m for m in selected(modules.values(), args.config) if m not in chosen
        ]
    if args.build:
        chosen += [m for m in modules.values() if m.always and m not in chosen]
    policy = FORCE if args.force else ALLOW if args.allow_changes else STRICT
    # A build goes by what Git tracks, which is quick to tell
    moved = update(chosen, policy, refresh=not args.build, untracked=not args.build)
    if not moved and not args.build:
        print("modules are up to date")
    return 0


def _status(modules, args):
    rows = []
    for module in modules.values():
        rows.append(
            {
                "name": module.name,
                "path": module.path,
                "url": module.url,
                "revision": module.revision,
                "pinned": module.pinned,
                "fetch": "always" if module.always else "on-demand",
                "head": head(module),
                "state": state(module),
            }
        )
    if args.json:
        print(json.dumps(rows, indent=2))
        return 0

    names = max(len(name) for name in modules)
    labels = max(len(module.label) for module in modules.values())
    for module, row in zip(modules.values(), rows, strict=True):
        path = os.path.relpath(module.path, args.workspace)
        print(
            f"{module.name:{names}}  {module.label:{labels}}  {row['state']:9}  {path}"
        )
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
