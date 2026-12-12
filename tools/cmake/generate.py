#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Source and header generators invoked from the CMake build."""

import argparse
import json
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

import gitinfo


def write_if_changed(path, content):
    """Leave the file (and its timestamp) alone when nothing changed, so
    dependents are not rebuilt for a no-op regeneration."""
    if os.path.exists(path):
        with open(path) as f:
            if f.read() == content:
                return False
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    with open(path, "w") as f:
        f.write(content)
    return True


# --- pbl/version.h ---------------------------------------------------------


def cmd_version(args):
    revision = gitinfo.get_git_revision()
    # Truncate the commit to fit in the versions struct. It may become
    # ambiguous, but that beats failing the build over a long hash.
    revision["COMMIT"] = revision["COMMIT"][:7]
    if len(revision["TAG"]) > 31:
        print(f"Git tag {revision['TAG']} is too long, truncating", file=sys.stderr)
        revision["TAG"] = revision["TAG"][:31]

    with open(args.template) as f:
        content = f.read()
    for key, value in revision.items():
        content = content.replace(f"@{key}@", str(value))
    write_if_changed(args.output, content)


# --- Hashed log strings ----------------------------------------------------


def cmd_loghash(args):
    from log_hashing.check_elf_log_strings import check_dict_log_strings
    from log_hashing.newlogging import get_log_dict_from_file

    log_dict = get_log_dict_from_file(args.elf)
    if not log_dict:
        sys.exit(f"Unable to get log strings from {args.elf}")

    output = check_dict_log_strings(log_dict)
    if output:
        sys.exit(output + "\nNewLogging string formatting error")

    with open(args.output, "w") as f:
        json.dump(log_dict, f, indent=2, sort_keys=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("version")
    p.add_argument("--template", required=True)
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_version)

    p = sub.add_parser("loghash")
    p.add_argument("--elf", required=True)
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_loghash)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
