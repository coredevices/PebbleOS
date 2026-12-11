#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Check the module changes of a pull request.

Usage: check-modules.py BASE HEAD
"""

import os
import re
import subprocess
import sys
import tempfile

import yaml

MANIFEST = "pbl.yml"


def git(*args, cwd=None, check=True):
    return subprocess.run(
        ["git", *args], cwd=cwd, capture_output=True, text=True, check=check
    )


def modules(rev):
    shown = git("show", f"{rev}:{MANIFEST}", check=False)
    if shown.returncode:
        return None
    manifest = (yaml.safe_load(shown.stdout) or {}).get("manifest")
    if manifest is None:
        return None
    return {m["name"]: m for m in manifest["modules"]}


def on_default_branch(module):
    with tempfile.TemporaryDirectory() as repo:
        git("init", "-q", "--bare", repo)
        git(
            "fetch", "-q", "--filter=tree:0", "--no-tags", module["url"], "HEAD",
            cwd=repo,
        )  # fmt: skip
        ancestor = git(
            "merge-base", "--is-ancestor", module["revision"], "FETCH_HEAD",
            cwd=repo, check=False,
        )  # fmt: skip
        return ancestor.returncode == 0


def main():
    head = sys.argv[2]
    base = git("merge-base", sys.argv[1], head).stdout.strip()
    before = modules(base)
    after = modules(head) or {}

    pending = False
    invalid = False
    for name, module in after.items():
        # Nothing to compare with before there was a manifest.
        if before is None:
            continue
        if name not in before:
            print(f"::error::Module {name} is new")
            invalid = True
            continue
        url = module["url"]
        if before[name]["url"] != url:
            print(
                f"::error::Module {name} URL changed from {before[name]['url']} to {url}"
            )
            invalid = True
        elif not re.fullmatch(r"[0-9a-f]{40}", module["revision"]):
            print(
                f"::warning::Module {name} is at {module['revision']}, not at a commit"
            )
            pending = True
        elif before[name]["revision"] != module["revision"]:
            where = f"Module {name} at {module['revision']}"
            if on_default_branch(module):
                print(f"{where} is on the default branch of {url}")
            else:
                print(f"::warning::{where} is not on the default branch of {url}")
                pending = True

    with open(os.environ.get("GITHUB_OUTPUT", "/dev/stdout"), "a") as f:
        f.write(f"pending={'true' if pending else 'false'}\n")

    if invalid:
        sys.exit(
            "::error::Module additions and URL changes need to be force-merged "
            "after review"
        )


if __name__ == "__main__":
    main()
