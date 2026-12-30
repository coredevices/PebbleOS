# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import sys
from pathlib import Path

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "libs" / "pbl-cli"))

from pbl import samples


def sample(name, integration=(), **kwargs):
    return samples.Sample(
        name, name, name, ("x",), integration=tuple(integration), **kwargs
    )


@pytest.fixture
def found():
    return [
        sample("a", ["qemu_pebble/m33", "obelix@pvt"]),
        sample("b", ["qemu_pebble/m33"]),
    ]


def test_integration_runs_each_sample_on_its_boards(found):
    pairs = samples.plan(found, integration=True)
    assert [(board, s.name) for board, s in pairs] == [
        ("obelix@pvt", "a"),
        ("qemu_pebble/m33", "a"),
        ("qemu_pebble/m33", "b"),
    ]


@pytest.mark.parametrize(
    "board, names",
    [
        ("qemu_pebble/m33", ["a", "b"]),
        ("obelix@pvt", ["a"]),
        ("obelix@dvt", []),
        ("asterix", []),
    ],
)
def test_board_filters_integration(found, board, names):
    pairs = samples.plan(found, board, integration=True)
    assert all(target == board for target, _ in pairs)
    assert [s.name for _, s in pairs] == names


def test_entry_without_revision_names_every_revision():
    assert sample("a", ["obelix"]).integrates("obelix@dvt")
    assert not sample("a", ["obelix@pvt"]).integrates("obelix@dvt")


def test_integration_entry_without_core_stands_for_each_core():
    found = [sample("a", ["disco", "qemu_pebble/m33"]), sample("b", ["disco/m7"])]
    pairs = samples.plan(
        found, integration=True, cores=lambda n: ["m4", "m7"] if n == "disco" else []
    )
    assert [(board, s.name) for board, s in pairs] == [
        ("disco/m4", "a"),
        ("disco/m7", "a"),
        ("disco/m7", "b"),
        ("qemu_pebble/m33", "a"),
    ]


def test_entry_without_core_names_every_core():
    assert sample("a", ["disco"]).integrates("disco/m4")
    assert sample("a", ["disco/m7"]).integrates("disco/m7")
    assert not sample("a", ["disco/m7"]).integrates("disco/m4")
    assert not sample("a", ["disco/m7"]).integrates("disco")


def test_without_integration_every_sample_is_for_the_board(found):
    pairs = samples.plan(found, "asterix")
    assert [(board, s.name) for board, s in pairs] == [
        ("asterix", "a"),
        ("asterix", "b"),
    ]


def test_integration_rejects_sample_without_boards(found):
    with pytest.raises(samples.SampleError, match="board: c$"):
        samples.plan(found + [sample("c")], integration=True)
    assert samples.plan(found + [sample("c")], "asterix")[-1][1].name == "c"


BOARDS = ("qemu_pebble/m33", "obelix@pvt", "nrf52dk", "disco/m4", "disco/m7")


def plan_patterns(found, board=None, available=lambda s, b: True):
    return [
        (target, s.name)
        for target, s in samples.plan(
            found,
            board,
            integration=True,
            cores=lambda n: ["m4", "m7"] if n == "disco" else [],
            boards=BOARDS,
            available=available,
        )
    ]


def test_pattern_names_the_integration_boards():
    assert plan_patterns([sample("a", ["*"])]) == [
        ("disco/m4", "a"),
        ("disco/m7", "a"),
        ("nrf52dk", "a"),
        ("obelix@pvt", "a"),
        ("qemu_pebble/m33", "a"),
    ]
    assert plan_patterns([sample("a", ["qemu_*", "*/m7"])]) == [
        ("disco/m7", "a"),
        ("qemu_pebble/m33", "a"),
    ]


def test_pattern_leaves_out_boards_the_sample_is_not_for():
    found = [sample("a", ["*"], skip=("disco", "nrf*"))]
    assert plan_patterns(found) == [("obelix@pvt", "a"), ("qemu_pebble/m33", "a")]
    found = [sample("a", ["*"], boards=("qemu_*",))]
    assert plan_patterns(found) == [("qemu_pebble/m33", "a")]
    found = [sample("a", ["*"])]
    available = lambda s, b: b.startswith("obelix")
    assert plan_patterns(found, available=available) == [("obelix@pvt", "a")]


def test_pattern_and_board():
    found = [sample("a", ["*"]), sample("b", ["nrf*"]), sample("c", ["obelix"])]
    assert plan_patterns(found, "disco/m4") == [("disco/m4", "a")]
    assert plan_patterns(found, "nrf52dk") == [("nrf52dk", "a"), ("nrf52dk", "b")]
    assert plan_patterns(found, "obelix@pvt") == [
        ("obelix@pvt", "a"),
        ("obelix@pvt", "c"),
    ]


def test_pattern_matching_no_board_is_an_error():
    with pytest.raises(samples.SampleError, match="nrf54\\* matches no board"):
        plan_patterns([sample("a", ["nrf54*"])])


def test_pattern_leaving_no_board_is_an_error():
    with pytest.raises(samples.SampleError, match="board: a$"):
        plan_patterns([sample("a", ["*"], boards=("asterix",))])


def test_boards_and_skip_take_patterns():
    s = sample("a", boards=("qemu_*", "disco/m7"), skip=("*/m4",))
    assert s.supports("qemu_pebble/m33")
    assert not s.supports("qemu_pebble/m4")
    assert s.supports("disco/m7")
    assert not s.supports("disco/m4")


def test_load_takes_patterns_outside_boards(tmp_path):
    (tmp_path / "sample.yml").write_text(
        "description: d\nexpect: [x]\nboards: [hdk]\nintegration: ['*']\n"
    )
    assert samples.load(str(tmp_path)).integration == ("*",)


def test_addons_per_board(tmp_path):
    (tmp_path / "sample.yml").write_text(
        "description: d\nexpect: [x]\naddons: {hdk: [lcd]}\nintegration: [hdk]\n"
    )
    s = samples.load(str(tmp_path))
    assert s.addons_for("hdk") == ("lcd",)
    assert s.addons_for("hdk@v2/m7") == ("lcd",)
    assert s.addons_for("disco/m7") == ()


def test_addons_for_every_board(tmp_path):
    (tmp_path / "sample.yml").write_text(
        "description: d\nexpect: [x]\naddons: [lcd]\nintegration: [hdk]\n"
    )
    assert samples.load(str(tmp_path)).addons_for("disco") == ("lcd",)


def test_addons_must_name_lists(tmp_path):
    (tmp_path / "sample.yml").write_text(
        "description: d\nexpect: [x]\naddons: {hdk: lcd}\nintegration: [hdk]\n"
    )
    with pytest.raises(samples.SampleError, match="addons must be"):
        samples.load(str(tmp_path))
