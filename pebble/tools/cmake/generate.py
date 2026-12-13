#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Source and header generators of the Pebble application, invoked from its
CMake build."""

import argparse
import json
import os

import wafshim

wafshim.setup_path()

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


def read_config(path):
    config = {}
    with open(path) as f:
        for line in f:
            line = line.strip()
            if not line or line.startswith("#") or "=" not in line:
                continue
            key, value = line.split("=", 1)
            if value.startswith('"') and value.endswith('"'):
                value = value[1:-1]
            config[key] = value
    return config


# --- System app registry (pebble/src/shell) --------------------------------


def cmd_app_registry(args):
    config = read_config(args.config)
    with open(args.input) as f:
        definition = json.load(f)

    system_apps = definition["system_apps"]

    def entry_enabled(entry):
        defines = entry.get("ifdefs") or []

        # Disabled overrides any define.
        if "DISABLED" in defines:
            return False
        # Kept around for legacy purposes.
        if "DEFAULT" in defines:
            return True
        if defines:
            return all(config.get(d) == "y" for d in defines)
        return True

    # Zeroed app ids indicate disabled apps.
    for entry in system_apps:
        if not entry_enabled(entry):
            entry["id"] = 0

    enabled_system_apps = [e for e in system_apps if e["id"] != 0]

    out = ["// @" + "generated -- DO NOT EDIT\n\n"]
    out.append('#include "system_app_ids.auto.h"\n')
    out.append('#include "pebble/process_management/app_install_manager.h"\n')
    out.append('#include "pebble/process_management/pebble_process_md.h"\n')
    out.append('#include "resource/resource_ids.auto.h"\n\n')
    out.extend(
        f"extern const PebbleProcessMd *{entry['md_fn']}(void);\n"
        for entry in enabled_system_apps
    )
    out.append("\n\nstatic const AppRegistryEntry APP_RECORDS[] = {\n")
    out.append("\n  // System Apps\n")
    for entry in enabled_system_apps:
        out.append(
            "  {{\n"
            "    .id = APP_ID_{enum},\n"
            "    .type = AppInstallStorageFw,\n"
            "    .md_fn = &{cb_str},\n"
            "    .color.argb = {color_argb8},\n"
            "  }},\n".format(
                enum=entry["enum"],
                cb_str=entry["md_fn"],
                color_argb8=entry.get("color_argb8", "GColorClearARGB8"),
            )
        )
    out.append("};\n")
    write_if_changed(args.registry, "".join(out))

    # Apps the sources assume exist always need a define.
    default_app_enums = ["ALARMS", "MUSIC", "SETTINGS"]
    out = ["// @" + "generated -- DO NOT EDIT\n\n"]
    out.append('#include "pebble/process_management/app_install_types.h"\n\n')
    built = []
    for entry in system_apps:
        built.append(entry["enum"])
        out.append(
            "#define APP_ID_{enum} ((AppInstallId) {id})\n".format(
                enum=entry["enum"], id=entry["id"]
            )
        )
    out.extend(
        f"#define APP_ID_{enum} ((AppInstallId) 0)\n"
        for enum in default_app_enums
        if enum not in built
    )
    write_if_changed(args.enum, "".join(out))


# --- applib_malloc ---------------------------------------------------------


def cmd_applib_malloc(args):
    import applib_malloc

    applib_malloc.generate_files(
        args.input, args.header, args.impl, args.min_sdk, args.no_size_checks
    )


# --- App SDK ---------------------------------------------------------------


def cmd_sdk_fonts_header(args):
    """The font keys apps may use, from the whitelist in
    exported_symbols.json. A platform frozen at an SDK revision only gets
    the fonts that existed by then."""
    from pebble_sdk_platform import pebble_platforms

    frozen_revision = pebble_platforms[args.platform].get("FROZEN_AT_REVISION")
    with open(args.input) as f:
        fonts = json.load(f)["fonts"]

    out = ["#pragma once\n", "\n"]
    for entry in fonts:
        if isinstance(entry, dict):
            name = entry["name"]
            added = entry.get("addedRevision")
            if (
                frozen_revision is not None
                and added is not None
                and added > frozen_revision
            ):
                continue
        else:
            name = entry
        out.append(f'#define FONT_KEY_{name} "RESOURCE_ID_{name}"\n')
    write_if_changed(args.output, "".join(out))


def cmd_pblboot_header(args):
    """Prepend the PBLBOOT image header. The boot priority is derived from
    the git tag so the bootloader always picks the newest image."""
    import pblboot

    revision = gitinfo.get_git_revision()
    priority = pblboot.boot_priority(revision["TAG"], int(revision["TIMESTAMP"]))
    if args.input.endswith(".bin"):
        pblboot.insert_header_bin(args.input, args.output, args.offset, priority)
    else:
        pblboot.insert_header_hex(args.input, args.output, args.offset, priority)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    sub = parser.add_subparsers(dest="command", required=True)

    p = sub.add_parser("app-registry")
    p.add_argument("--input", required=True)
    p.add_argument("--registry", required=True)
    p.add_argument("--enum", required=True)
    p.add_argument("--config", required=True)
    p.set_defaults(func=cmd_app_registry)

    p = sub.add_parser("applib-malloc")
    p.add_argument("--input", required=True)
    p.add_argument("--header", required=True)
    p.add_argument("--impl", required=True)
    p.add_argument("--min-sdk", type=int, required=True)
    p.add_argument(
        "--no-size-checks",
        action="store_true",
        help="skip the 3.x app ABI size checks (host builds, whose pointers are wider)",
    )
    p.set_defaults(func=cmd_applib_malloc)

    p = sub.add_parser("sdk-fonts-header")
    p.add_argument("--input", required=True)
    p.add_argument("--output", required=True)
    p.add_argument("--platform", required=True)
    p.set_defaults(func=cmd_sdk_fonts_header)

    p = sub.add_parser("pblboot-header")
    p.add_argument("--input", required=True)
    p.add_argument("--output", required=True)
    p.add_argument("--offset", type=int, required=True)
    p.set_defaults(func=cmd_pblboot_header)

    args = parser.parse_args()
    args.func(args)


if __name__ == "__main__":
    main()
