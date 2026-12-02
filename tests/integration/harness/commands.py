# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The console commands the harness uses, as the firmware spells them: the
shell (CONFIG_SHELL), or the prompt it replaced."""

from harness.build import FIRMWARE
from harness.errors import Unsupported

SHELL = {
    "app_launch": "pebble app launch {id}",
    "app_list": "pebble app list",
    "bt_airplane": "pebble bt airplane {mode}",
    "bt_mac": "pebble bt mac",
    "bt_pairing": "pebble bt pairing",
    "bt_rediscover": "pebble bt rediscover",
    "bt_status": "pebble bt status",
    "bt_unpair": "bt bond wipe",
    "click": "pebble button click {button}",
    "click_multiple": "pebble button multi {button} {presses} {hold_ms} {gap_ms}",
    "modals": "pebble ui modals",
    "reset": "pebble sys reset",
    "rx_disable": "console rx_disable {seconds}",
    "set_time": "pebble time set {timestamp}",
    "tz_clear": "pebble time tz_clear",
    "version": "pebble version",
    "windows": "pebble ui windows",
}

# Another application than the firmware has the shell without the
# firmware's commands: the one every shell has tells that it answers.
APPLICATION = {
    "version": "help",
}

PROMPT = {
    "app_launch": "app launch {id}",
    "app_list": "app list",
    "click": "click short {button}",
    "click_multiple": "click multiple {button} {presses} {hold_ms} {gap_ms}",
    "modals": "modal stack",
    "reset": "reset",
    "rx_disable": "console disable rx {seconds}",
    "set_time": "set time {timestamp}",
    "version": "version",
    "windows": "window stack",
}


def command(build, name, **args):
    """Command ``name`` with ``args``, for ``build``'s console."""
    shell = bool(build.config.get("CONFIG_SHELL"))
    if build.application != FIRMWARE:
        table = APPLICATION
    else:
        table = SHELL if shell else PROMPT
    if name not in table:
        raise Unsupported(
            f"no {name!r} command in the {'shell' if shell else 'prompt'}"
        )
    return table[name].format(**args)
