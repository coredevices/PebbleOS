# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The tools of the cross toolchain, by the prefix CROSS_COMPILE names them with.

The build passes on the prefix of the toolchain it found in $CROSS_COMPILE, a full path. Run on
their own, the tools take the first Arm toolchain on PATH, the PebbleOS SDK's first, unless
$CROSS_COMPILE names one.
"""

import os
import shutil

ARM_PREFIXES = ("arm-pebbleos-eabi-", "arm-none-eabi-")


def prefix(name="gcc"):
    """The prefix of the toolchain that has ``name``."""
    value = os.environ.get("CROSS_COMPILE")
    if value:
        return value
    return next((p for p in ARM_PREFIXES if shutil.which(p + name)), ARM_PREFIXES[-1])


def tool(name):
    """The toolchain's tool ``name``, as a command."""
    return prefix(name) + name


def which(name):
    """The path of the toolchain's tool ``name``, or None when it is not there."""
    return shutil.which(tool(name))
