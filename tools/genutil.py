# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Helpers shared by the generators the CMake builds run."""

import os


def read_dotconfig(path):
    """The symbols of a Kconfig .config, as strings without quotes."""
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


def write_if_changed(path, content):
    """Leave the file (and its timestamp) alone when nothing changed, so
    dependents are not rebuilt for a no-op regeneration."""
    if os.path.exists(path):
        with open(path) as f:
            if f.read() == content:
                return
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    with open(path, "w") as f:
        f.write(content)
