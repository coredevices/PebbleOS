# SPDX-FileCopyrightText: 2026 Justin Mitchell
# SPDX-License-Identifier: Apache-2.0

"""Check the optional system font substitution without a trainer or stock font files."""

import hashlib
import json
import subprocess
import sys
import zipfile
from pathlib import Path

import pytest

TOOLS = Path(__file__).resolve().parents[1]
sys.path.append(str(TOOLS / "cmake"))

import wafshim

wafshim.setup_path()

from freeink import system_assets
from resources.types.resource_ball import ResourceBall
from resources.types.resource_definition import ResourceDefinition, StorageType
from resources.types.resource_object import ResourceObject


def _fixture(root, *, menus=False, length=256):
    fonts = {"GOTHIC_14": b"regular", "FONT_FALLBACK_INTERNAL": b"regular"}
    items = [
        ResourceObject(ResourceDefinition("font", "GOTHIC_14", None), b"regular"),
        ResourceObject(ResourceDefinition("raw", "CLOCK", None), b"clock"),
        ResourceObject(
            ResourceDefinition(
                "font", "FONT_FALLBACK_INTERNAL", None, StorageType.builtin
            ),
            b"regular",
        ),
        ResourceObject(
            ResourceDefinition("raw", "STRINGS", None, StorageType.pfs), b"text"
        ),
    ]
    ResourceBall(items, []).dump(wafshim.Node(str(root / "stock.resball")))
    files = system_assets.MODEL + (system_assets.MENU if menus else ())
    for name in files:
        (root / name).write_bytes(
            bytes(length) if name == "experts.bin" else name.encode()
        )
    manifest = {
        "version": 2,
        "menus": menus,
        "files": system_assets.signature(root, files),
        "fonts": {k: hashlib.sha256(v).hexdigest() for k, v in fonts.items()},
    }
    (root / "manifest.json").write_text(json.dumps(manifest))


def _replace(root):
    system_assets.replace(root, root / "stock.resball", root / "new.resball")
    return ResourceBall.load(root / "new.resball").resource_objects


@pytest.mark.parametrize("menus", [False, True])
def test_resource_order_and_fonts(tmp_path, menus):
    _fixture(tmp_path, menus=menus)
    expected = [
        ("GOTHIC_14", b"\0"),
        ("CLOCK", b"clock"),
        ("FREEINK_SYSTEM", bytes(256)),
    ]
    if menus:
        expected.append(("FREEINK_MENUS", b"menus.bin"))
    expected += [("FONT_FALLBACK_INTERNAL", b"\0"), ("STRINGS", b"text")]
    items = _replace(tmp_path)
    assert [(r.definition.name, r.data) for r in items] == expected
    assert [r.definition.storage for r in items] == (
        [StorageType.pbpack] * (len(items) - 2) + [StorageType.builtin, StorageType.pfs]
    )
    assert (
        ResourceBall.load(tmp_path / "stock.resball").resource_objects[0].data
        == b"regular"
    )


def test_changed_stock_or_weights_require_retraining(tmp_path):
    _fixture(tmp_path, menus=True)
    path = tmp_path / "stock.resball"
    ball = ResourceBall.load(path)
    ball.resource_objects[0].data = b"updated"
    ball.dump(wafshim.Node(str(path)))
    with pytest.raises(ValueError, match="System fonts changed"):
        _replace(tmp_path)
    (tmp_path / "menus.bin").write_bytes(b"other")
    with pytest.raises(ValueError, match="mismatched"):
        _replace(tmp_path)
    assert not (tmp_path / "new.resball").exists()


@pytest.mark.parametrize("length", [0, 255, 257])
def test_resources_must_contain_complete_groups(tmp_path, length):
    _fixture(tmp_path, length=length)
    with pytest.raises(ValueError, match="256-byte"):
        _replace(tmp_path)
    assert not (tmp_path / "new.resball").exists()


@pytest.mark.parametrize(
    "platform, custom, error",
    [
        ("flint", False, "SHA-256 mismatch"),
        ("flint", True, "Choose either"),
        ("unknown", False, "No prebuilt FreeInk fonts"),
    ],
)
def test_unverified_kit_is_never_extracted(tmp_path, platform, custom, error):
    kit = tmp_path / "kit.zip"
    with zipfile.ZipFile(kit, "w") as data:
        data.writestr("FreeInkType-Pebble-0.1.0/flint/FreeInkModel.inc", b"invalid")
    result = subprocess.run(
        [
            "cmake",
            f"-DPROJECT_BINARY_DIR={tmp_path}",
            f"-DCONFIG_PLATFORM_NAME={platform}",
            f"-DFREEINK_SYSTEM_DIR={tmp_path if custom else ''}",
            f"-DFREEINK_SYSTEM_ZIP={kit}",
            "-P",
            TOOLS.parent / "cmake/freeink.cmake",
        ],
        check=False,
        capture_output=True,
        text=True,
    )
    assert result.returncode != 0
    assert error in result.stderr
    assert not (tmp_path / "freeink").exists()
