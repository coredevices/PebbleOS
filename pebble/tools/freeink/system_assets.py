# SPDX-FileCopyrightText: 2026 Justin Mitchell
# SPDX-License-Identifier: Apache-2.0

"""Substitute checked FreeInkType weights in a local PebbleOS resource build."""

import argparse
import hashlib
import json
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]

MODEL = ("FreeInkModel.inc", "FreeInkSlots.inc", "experts.bin")
MENU = ("FreeInkMenus.h", "FreeInkDictionary.inc", "menus.bin")


def signature(root, names):
    return {
        file: hashlib.sha256((root / file).read_bytes()).hexdigest() for file in names
    }


def replace(root, source, output):
    sys.path.append(str(ROOT / "pebble/tools/cmake"))
    import wafshim

    wafshim.setup_path()
    from resources.generators import order_resource_objects
    from resources.types.resource_ball import ResourceBall
    from resources.types.resource_definition import ResourceDefinition
    from resources.types.resource_object import ResourceObject

    manifest = json.loads((root / "manifest.json").read_text())
    files = signature(root, MODEL + (MENU if manifest["menus"] else ()))
    if manifest.get("version") != 2 or files != manifest["files"]:
        raise ValueError(
            "Incomplete or mismatched FreeInk files. Regenerate the model."
        )
    expected = manifest["fonts"]
    ball = ResourceBall.load(source)
    found = {
        item.definition.name: hashlib.sha256(item.data).hexdigest()
        for item in ball.resource_objects
        if item.definition.type == "font"
    }
    if expected != found:
        raise ValueError(
            "System fonts changed. Retrain from this board's current stock build."
        )
    model = (root / "experts.bin").read_bytes()
    if not model or len(model) % 256:
        raise ValueError("Expected an integral number of 256-byte experts")
    for item in ball.resource_objects:
        if item.definition.type == "font":
            # Keep ids for legacy font keys. The firmware supplies all metrics.
            item.data = b"\0"
    ball.resource_objects.append(
        ResourceObject(ResourceDefinition("raw", "FREEINK_SYSTEM", None), model)
    )
    if manifest["menus"]:
        ball.resource_objects.append(
            ResourceObject(
                ResourceDefinition("raw", "FREEINK_MENUS", None),
                (root / "menus.bin").read_bytes(),
            )
        )
    ball.resource_objects = order_resource_objects(ball.resource_objects)
    ball.dump(wafshim.Node(str(output)))
    print(
        f"Replaced {len(found)} system fonts with {len(model)} bytes of shared external weights"
    )


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("root", type=Path)
    parser.add_argument("source", type=Path)
    parser.add_argument("output", type=Path)
    opt = parser.parse_args()
    replace(opt.root, opt.source, opt.output)
