# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Fetching PebbleOS into the workspace of an application.

The modules of a workspace are PebbleOS's to manage, with its
``tools/modules.py``. That cannot fetch PebbleOS itself the first time, so
this does, and no more than that: once it is there, PebbleOS is updated
like any other module.
"""

import fcntl
import os
import subprocess

from pbl import util
from pbl.workspace import WORKSPACE_FILE, WorkspaceError


def _git(*args, cwd, check=True):
    proc = subprocess.run(
        ["git", *args], cwd=cwd, capture_output=True, text=True, check=False
    )
    if check and proc.returncode:
        raise WorkspaceError(f"git {' '.join(args)} failed:\n{proc.stderr.strip()}")
    return proc


def fetch_pebbleos(workspace):
    """Check PebbleOS out at the revision the manifest names, when the
    workspace is an application's and it is not there yet."""
    if not workspace.is_application:
        return
    path = workspace.topdir
    if os.path.isfile(os.path.join(path, WORKSPACE_FILE)):
        return
    if os.path.isdir(path) and os.listdir(path):
        raise WorkspaceError(f"{path} is not empty and not a PebbleOS checkout")

    try:
        url = workspace.pebbleos["url"]
        revision = workspace.pebbleos["revision"]
    except KeyError as e:
        raise WorkspaceError(
            f"invalid {WORKSPACE_FILE}: pebbleos needs a url and a revision"
        ) from e

    # One run at a time fetches it, the others finding it there
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path + ".lock", "w") as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        if os.path.isfile(os.path.join(path, WORKSPACE_FILE)):
            return
        util.inf(f"Fetching PebbleOS at {revision}")
        os.makedirs(path, exist_ok=True)
        _git("init", "-q", path, cwd=workspace.root)
        _git("remote", "add", "origin", url, cwd=path)
        # A commit, or a ref as given, else under refs/, as pull/12/head is.
        for ref in (revision, "refs/" + revision):
            fetched = _git(
                "fetch", "-q", "--depth", "1", url, ref, cwd=path, check=False
            )
            if fetched.returncode == 0:
                break
        else:
            raise WorkspaceError(f"{url} has no {revision}:\n{fetched.stderr.strip()}")
        _git("checkout", "-q", "--detach", "FETCH_HEAD", cwd=path)
        # What PebbleOS, managing itself from now on, tells a ref was resolved to
        commit = _git("rev-parse", "HEAD", cwd=path).stdout.strip()
        if commit != revision:
            _git("config", "--local", "pbl.ref", revision, cwd=path)
            _git("config", "--local", "pbl.commit", commit, cwd=path)
        if not os.path.isfile(os.path.join(path, WORKSPACE_FILE)):
            raise WorkspaceError(
                f"{url} at {revision} is not PebbleOS: no {WORKSPACE_FILE}"
            )
