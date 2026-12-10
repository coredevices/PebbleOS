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


# --- Analytics heartbeat layout --------------------------------------------

ANALYTICS_HEADER = [
    ("version", "uint8", 1),
    ("timestamp", "uint64", 8),
    ("build_id", "bytes", 20),
]
ANALYTICS_TYPES = {
    "u": "uint32",
    "s": "int32",
    "U": "uint32",
    "S": "int32",
    "t": "uint32",
}


def cmd_analytics(args):
    from elftools.elf.elffile import ELFFile

    with open(args.elf, "rb") as f:
        elf = ELFFile(f)
        schema = elf.get_section_by_name(".analytics_schema")
        if schema is None:
            sys.exit(f"No .analytics_schema section in {args.elf}")
        data = schema.data()
        note = elf.get_section_by_name(".note.gnu.build-id")
        build_id = next(note.iter_notes())["n_desc"] if note else None

    fields = []
    offset = 0
    for name, type_name, size in ANALYTICS_HEADER:
        fields.append({"name": name, "type": type_name, "offset": offset, "size": size})
        offset += size

    metrics = []
    # Entries are NUL-terminated strings, none of them empty
    version, *parts = [f for f in data.split(b"\0") if f]
    for name, desc in zip(parts[0::2], parts[1::2]):
        name, desc = name.decode(), desc.decode()
        kind, arg = desc[0], desc[1:]
        if kind == "z":
            metric = {
                "name": name,
                "type": "string",
                "offset": offset,
                "size": int(arg) + 1,
            }
        elif kind in ANALYTICS_TYPES:
            metric = {
                "name": name,
                "type": ANALYTICS_TYPES[kind],
                "offset": offset,
                "size": 4,
            }
            if kind == "t":
                metric["unit"] = "ms"
            if kind in "US":
                metric["scale"] = int(arg)
                metric["scale_offset"] = offset + 4
                metric["size"] = 6
        else:
            sys.exit(f"{name}: unknown analytics metric type {desc!r}")
        metrics.append(metric)
        offset += metric["size"]

    layout = {
        "version": int(version),
        "build_id": build_id,
        "size": offset,
        "endianness": "little",
        "header": fields,
        "metrics": metrics,
    }
    write_if_changed(args.output, json.dumps(layout, indent=2) + "\n")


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

    p = sub.add_parser("analytics")
    p.add_argument("--elf", required=True)
    p.add_argument("--output", required=True)
    p.set_defaults(func=cmd_analytics)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
