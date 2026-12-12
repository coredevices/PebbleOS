# SPDX-FileCopyrightText: 2024 Google LLC
# SPDX-License-Identifier: Apache-2.0


import json
import string
import uuid

# The platforms PebbleProcessInfoFlags has a value for.
PLATFORM_FLAGS = ("aplite", "basalt", "chalk", "diorite", "emery", "flint", "gabbro")

# This file parses appinfo.json and generates a C file that get's built into
# the pebble app binary.
# See http://wiki.hq.getpebble.com/wiki/index.php/Software/Formats/AppinfoJson
# for details on the format.


def generate_appinfo(input_filename, output_filename):
    with open(input_filename) as json_file:
        try:
            app_info = json.load(json_file)
        except ValueError as e:
            raise RuntimeError("Could not parse appinfo.json file: " + str(e))
    generate_appinfo_c(app_info, output_filename)


def platform_info_initializer(desc, app_memory=None, max_display=None):
    """The PebblePlatformInfo of a platform, from its description. A flexible
    binary's display size is the largest it draws to, and its features are
    those it requires; `app_memory` and `max_display` are what its project
    asks for in place of the defaults."""
    from pebble_sdk_platform import ABIS, FEATURES, flexible_max_display

    flexible = desc.get("flexible", False)
    display = desc["display"]
    # PebblePlatformDisplayShape
    shape = {"rect": 0, "round": 1, "any": 2}[display["shape"]]
    # 64 colours, or black and white; 0 for one built for both
    color_depth = {"any": 0, True: 6, False: 1}[display["color"]]
    has = desc["requires"] if flexible else desc.get("features", [])
    features = sum(1 << bit for bit, feature in enumerate(FEATURES) if feature in has)
    if not (flexible and app_memory):
        app_memory = desc["limits"]["app_memory"]
    if flexible:
        width, height = flexible_max_display(max_display)
    else:
        width, height = display["width"], display["height"]
    fields = (
        "PROCESS_PLATFORM_INFO_VERSION",
        "sizeof(PebblePlatformInfo)",
        str(ABIS.index(desc["abi"]) + 1),
        str(shape),
        str(width),
        str(height),
        f"{features:#x}",
        # What an app of the platform is given, rounded up
        str(-(-app_memory // 1024)),
        str(color_depth),
        # It works with whichever of its resource packs it is installed with.
        "PROCESS_PLATFORM_INFO_FLAG_FLEXIBLE | PROCESS_PLATFORM_INFO_FLAG_RESOURCE_SET"
        if flexible
        else "0",
    )
    return f"{{ {', '.join(fields)} }}"


def _platform_info(platform_name, app_info):
    """The PebblePlatformInfo of a platform, or None for a frozen one: the
    firmware knows those, and their SDK does not know the record."""
    from pebble_sdk_platform import pebble_platforms

    platform = pebble_platforms[platform_name]
    if "FROZEN_AT_REVISION" in platform:
        return None
    return platform_info_initializer(
        platform["DESCRIPTOR"], app_info.get("appMemory"), app_info.get("maxDisplay")
    )


def generate_appinfo_c(app_info, output_filename, platform_name=None):
    # Handle top level options
    try:
        app_uuid = uuid.UUID(app_info["uuid"])
    except KeyError:
        raise RuntimeError("Could not find $.uuid in appinfo.json")
    uuid_initializer_string = "{{ {} }}".format(
        ", ".join([f"0x{b:02X}" for b in app_uuid.bytes])
    )

    try:
        name = app_info["shortName"]
    except KeyError:
        raise RuntimeError("Could not find $.shortName in appinfo.json")

    try:
        company_name = app_info["companyName"]
    except KeyError:
        raise RuntimeError("Could not find $.companyName in appinfo.json")

    try:
        version_label = app_info["versionLabel"]
        version_label_major = 0
        version_label_minor = 0
        version_label_list = version_label.split(".")
        if len(version_label_list) >= 1:
            version_label_major = version_label_list[0]
        if len(version_label_list) >= 2:
            version_label_minor = version_label_list[1]
        # Note app versions are encouraged to contain a third semver patch
        # version number which is discarded here, causing the C-side
        # PebbleProcessInfo.process_version to mismatch the version presented
        # in the .pbw and appstore.

        # validate versionLabel range [0-255] and int-characters
        try:
            if int(version_label_major) < 0 or int(version_label_major) > 255:
                raise ValueError
            if int(version_label_minor) < 0 or int(version_label_minor) > 255:
                raise ValueError
        except ValueError:
            raise RuntimeError(
                "appinfo.json versionLabel contains invalid or out of range values [0-255]"
            )

    except KeyError:
        raise RuntimeError("Could not find $.versionLabel in appinfo.json")

    # Handle 'watchapp' options
    try:
        is_watchface = app_info["watchapp"]["watchface"]
    except KeyError:
        is_watchface = False

    try:
        only_shown_on_communication = app_info["watchapp"]["onlyShownOnCommunication"]
    except KeyError:
        only_shown_on_communication = False

    try:
        is_hidden = app_info["watchapp"]["hiddenApp"]
    except KeyError:
        is_hidden = False

    # Handle 'resources' options
    icon_resource_id = None
    try:
        for r in app_info["resources"]["media"]:
            if r.get("menuIcon"):
                if icon_resource_id is not None:
                    raise RuntimeError(
                        "More than one resource is set to be your menuIcon!"
                    )
                icon_resource_id = "RESOURCE_ID_" + r["name"]
    except KeyError:
        pass
    if icon_resource_id is None:
        icon_resource_id = "DEFAULT_MENU_ICON"

    try:
        project_type = app_info["projectType"]
        is_moddable = project_type == "moddable"
    except KeyError:
        is_moddable = False

    flags = []
    if is_watchface:
        flags.append("PROCESS_INFO_WATCH_FACE")
    if only_shown_on_communication:
        flags.append("PROCESS_INFO_VISIBILITY_SHOWN_ON_COMMUNICATION")
    if is_hidden:
        flags.append("PROCESS_INFO_VISIBILITY_HIDDEN")
    if is_moddable:
        flags.append("PROCESS_INFO_MODDABLE_APP")
    platform_info = None
    if platform_name in PLATFORM_FLAGS:
        flags.append(f"PROCESS_INFO_PLATFORM_{platform_name.upper()}")
    elif platform_name:
        flags.append("PROCESS_INFO_PLATFORM_OTHER")
    if platform_name:
        platform_info = _platform_info(platform_name, app_info)
        if platform_info:
            flags.append("PROCESS_INFO_HAS_PLATFORM_INFO")

    if len(flags):
        flags_string = " | ".join(flags)
    else:
        flags_string = "0"

    with open(output_filename, "w") as f:
        f.write('#include "pebble_process_info.h"\n')
        f.write('#include "src/resource_ids.auto.h"\n')
        f.write(
            PEBBLE_APP_INFO_TEMPLATE.substitute(
                version_major=version_label_major,
                version_minor=version_label_minor,
                name=name,
                company=company_name,
                icon_resource_id=icon_resource_id,
                flags=flags_string,
                uuid=uuid_initializer_string,
            )
        )
        if platform_info:
            f.write(
                PEBBLE_PLATFORM_INFO_TEMPLATE.substitute(platform_info=platform_info)
            )


PEBBLE_APP_INFO_TEMPLATE = string.Template("""
const PebbleProcessInfo __pbl_app_info __attribute__((__section__(".pbl_header"), __used__)) = {
  .header = "PBLAPP",
  .struct_version = { PROCESS_INFO_CURRENT_STRUCT_VERSION_MAJOR, PROCESS_INFO_CURRENT_STRUCT_VERSION_MINOR },
  .sdk_version = { PROCESS_INFO_CURRENT_SDK_VERSION_MAJOR, PROCESS_INFO_CURRENT_SDK_VERSION_MINOR },
  .process_version = { ${version_major}, ${version_minor} },
  .load_size = 0xb6b6,
  .offset = 0xb6b6b6b6,
  .crc = 0xb6b6b6b6,
  .name = "${name}",
  .company = "${company}",
  .icon_resource_id = ${icon_resource_id},
  .sym_table_addr = 0xA7A7A7A7,
  .flags = ${flags},
  .num_reloc_entries = 0xdeadcafe,
  .uuid = ${uuid},
  .virtual_size = 0xb6b6
};
""")

PEBBLE_PLATFORM_INFO_TEMPLATE = string.Template("""
const PebblePlatformInfo __pbl_platform_info __attribute__((__section__(".pbl_platform"), __used__)) = ${platform_info};
""")
