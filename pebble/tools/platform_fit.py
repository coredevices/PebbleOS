# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Which binaries of a pbw a watch runs (docs/sdk/platforms.md).

The rule, as whatever installs a pbw applies it: the phone app, pebble-tool.
Each has its own implementation; tests/platform_fit_cases.json is the table
of cases all of them are held to, this one included.

A platform is described as in the `platform` object of a pbw's
manifest.json: name, abi, display, features and limits.app_memory. A
flexible binary is marked `flexible`, has a display without a size, and
lists the features it cannot run without as `requires`. One built for both
shapes has the shape "any", and one built for both colour depths the colour
"any". Its display may say the largest it draws to, as
`maxWidth` and `maxHeight`.
"""

# Oldest first. A platform that is not listed is newer than these.
AGE = ("aplite", "basalt", "chalk", "diorite", "emery", "flint", "gabbro")

SHAPES = ("rect", "round")


def _drawn(display, built_for):
    """What a flexible binary draws to on a display: all of it, up to the
    largest it draws to."""
    return (
        min(display["width"], built_for.get("maxWidth") or display["width"]),
        min(display["height"], built_for.get("maxHeight") or display["height"]),
    )


def fits(watch, binary):
    """Whether a watch runs a binary built for another platform, or a
    flexible one built for every display of a shape and colour depth."""
    display, built_for = watch["display"], binary["display"]
    shape = built_for["shape"]
    if shape == "any" and binary.get("flexible") and display["shape"] in SHAPES:
        shape = display["shape"]
    color = built_for["color"]
    if color == "any":
        # Only a flexible binary asks the watch.
        if not binary.get("flexible"):
            return False
        color = display["color"]
    if not (
        binary["abi"] == watch["abi"]
        and shape in SHAPES
        and shape == display["shape"]
        and (display["color"] or not color)
        and binary["limits"]["app_memory"] <= watch["limits"]["app_memory"]
    ):
        return False
    if binary.get("flexible"):
        # A larger display shows it in a part of itself, which a round one
        # cannot.
        if display["shape"] == "round" and _drawn(display, built_for) != (
            display["width"],
            display["height"],
        ):
            return False
        # A feature this does not know is one the watch does not have.
        return set(binary.get("requires", [])) <= set(watch.get("features", []))
    return (
        built_for["width"] <= display["width"]
        and built_for["height"] <= display["height"]
    )


def _rank(watch, binary):
    display, built_for = watch["display"], binary["display"]
    name = binary["name"]
    flexible = binary.get("flexible", False)
    if flexible:
        width, height = _drawn(display, built_for)
    else:
        width, height = built_for["width"], built_for["height"]
    area = width * height
    return (
        name != watch["name"],
        flexible or built_for != display,
        # One built for the watch's colour depth before one that asks for
        # it, and that before one that draws in black and white.
        0
        if flexible and built_for["color"] == display["color"]
        else 1
        if flexible and built_for["color"] == "any"
        else 2,
        -len(binary.get("requires", [])) if flexible else 0,
        -area,
        # One built for the watch's shape before one that asks for it.
        flexible and built_for["shape"] != display["shape"],
        built_for["color"] != display["color"],
        -(AGE.index(name) if name in AGE else len(AGE)),
        name,
    )


def best_first(watch, binaries):
    """The binaries a watch runs, the one to install first."""
    return sorted(
        (b for b in binaries if fits(watch, b)), key=lambda b: _rank(watch, b)
    )
