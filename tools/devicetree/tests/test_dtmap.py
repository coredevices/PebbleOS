# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import os
import re
import shutil
import subprocess
import sys
from pathlib import Path

import pytest
import yaml

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

import dtmap
import fdt
from fdt import DtError

REPO = Path(__file__).resolve().parents[3]


def dtc():
    if shutil.which("dtc") is None:
        if os.environ.get("CI"):
            pytest.fail("needs dtc")
        pytest.skip("needs dtc")
    return "dtc"


CLASSES = {
    "clk": {
        "class": "clk",
        "type": "struct clk_ctrl",
        "include": "clk.h",
        "provides": {"clock": "CLK(&{sym}, {0})"},
    },
    "intc": {
        "class": "intc",
        "type": "struct intc",
        "include": "intc.h",
        "provides": {"irq": "IRQ(&{sym}, {0})"},
    },
    "pinctrl": {"class": "pinctrl", "type": "struct pin_state", "include": "pinctrl.h"},
    "bus": {
        "class": "bus",
        "type": "struct bus",
        "include": "bus.h",
        "provides": {"bus": "&{sym}"},
    },
    "sensor": {"class": "sensor", "type": "struct sensor", "include": "sensor.h"},
    "gpio": {
        "class": "gpio",
        "type": "struct port",
        "include": "gpio.h",
        "provides": {"gpio": "PIN(&{sym}, {0}, {1})"},
        "absent": {"gpio": "NO_PIN"},
    },
}

SPECS = {
    "acme,ctrl": {
        "compatible": "acme,ctrl",
        "config": "CTRL",
        "class": ["clk", "intc"],
        "symbol": {"clk": "acme_clk", "intc": "acme_intc"},
    },
    "acme,pinctrl": {
        "compatible": "acme,pinctrl",
        "config": "PINCTRL",
        "class": "pinctrl",
        "pinctrl": {
            "define": "PIN_STATE",
            "pin": "{pin}_{function}",
            "flags": {"input-enable": "INPUT"},
            "values": {"drive-strength": "DRIVE_{value}"},
        },
    },
    "acme,bus": {
        "compatible": "acme,bus",
        "config": "BUS",
        "class": "bus",
        "define": "BUS_DT_DEFINE",
        "args": [
            {"name": True},
            {"reg": 0},
            {"irq": 0},
            {"clock": 0},
            {"prop": "clock-frequency", "default": 100},
            {"pinctrl": "default", "default": "nullptr"},
        ],
    },
    "acme,sensor": {
        "compatible": "acme,sensor",
        "config": "SENSOR",
        "class": "sensor",
        "define": "SENSOR_DT_DEFINE",
        "args": [
            {"parent": "bus"},
            {"reg": 0},
            {
                "strings": "mount-matrix",
                "default": [1, 0],
                "wrap": "MAP",
                "field": "axes",
            },
        ],
    },
}

DTS = """
/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    ctrl: ctrl@1000 {
        compatible = "acme,ctrl";
        reg = <0x1000 0x100>;
        #clock-cells = <1>;
        #interrupt-cells = <1>;
        interrupt-controller;
    };
    pinctrl: pinctrl@1100 {
        compatible = "acme,pinctrl";
        reg = <0x1100 0x100>;
        bus_default: state {
            scl {
                pins = "PA1";
                function = "scl";
                input-enable;
                drive-strength = <8>;
            };
        };
        unused_default: unused {
            scl {
                pins = "PA2";
                function = "scl";
            };
        };
    };
    bus: bus@2000 {
        compatible = "acme,bus";
        reg = <0x2000 0x100>;
        interrupt-parent = <&ctrl>;
        interrupts = <7>;
        clocks = <&ctrl 3>;
        pinctrl-0 = <&bus_default>;
        pinctrl-names = "default";
        clock-frequency = <400>;
        %(bus)s
        #address-cells = <1>;
        #size-cells = <0>;
        sensor: sensor@30 {
            compatible = "acme,sensor";
            reg = <0x30>;
            mount-matrix = "-1", "0";
            %(sensor)s
        };
    };
};
"""

ALL = ("CTRL", "PINCTRL", "BUS", "SENSOR")


def spec(name, data=None, include_dir=None):
    return dtmap.Spec(
        name, data if data is not None else SPECS[name], CLASSES, include_dir
    )


def generate(tmp_path, config=ALL, bus="", sensor="", specs=None, dts=DTS):
    path = tmp_path / "t.dts"
    path.write_text(dts % {"bus": bus, "sensor": sensor})
    dtb = tmp_path / "t.dtb"
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {name: spec(name) for name in SPECS}
    loaded.update(specs or {})
    gen = dtmap.Generator(fdt.load(dtb), loaded, set(config))
    gen.run()
    return gen


def body(gen):
    return "\n".join(line for out in gen.outputs.values() for line in out.body)


def instances(gen, name):
    return gen.instances()[f"pbl/devicetree/instances/{name}.inc"]


def test_instances_go_to_their_driver(tmp_path):
    gen = generate(tmp_path)
    bus = instances(gen, "acme_bus")
    sensor = instances(gen, "acme_sensor")
    assert (
        'BUS_DT_DEFINE(dt_bus, "bus", 0x2000, IRQ(&acme_intc, 7), CLK(&acme_clk, 3), 400, '
        "&dt_bus_default);" in bus
    )
    assert "SENSOR" not in bus
    assert "SENSOR_DT_DEFINE(dt_sensor, &dt_bus, 0x30, .axes = MAP(-1, 0));" in sensor


def test_instance_files_only_include_class_headers(tmp_path):
    gen = generate(tmp_path)
    assert set(re.findall(r"#include <(.+)>", instances(gen, "acme_bus"))) == {
        "clk.h",
        "intc.h",
        "pbl/devicetree/devices.h",
    }
    assert set(re.findall(r"#include <(.+)>", instances(gen, "acme_sensor"))) == {
        "bus.h",
        "pbl/devicetree/devices.h",
    }


def test_specs_hold_no_policy():
    for key in ("include", "type", "irqs", "export"):
        with pytest.raises(DtError, match="unknown"):
            spec("spec", {"compatible": "a,b", "config": "X", key: "x"})


def test_pin_states_go_to_the_pin_controller(tmp_path):
    gen = generate(tmp_path)
    pinctrl = instances(gen, "acme_pinctrl")
    assert "PIN_STATE(dt_bus_default, PA1_SCL | INPUT | DRIVE_8);" in pinctrl
    assert "PIN_STATE" not in instances(gen, "acme_bus")
    assert "extern const struct pin_state dt_bus_default;" in gen.header()


def test_pin_states_from_pinmux_cells(tmp_path):
    data = {
        **SPECS["acme,pinctrl"],
        "pinctrl": {
            "define": "PIN_STATE",
            "pinmux": "PINMUX({value:#x})",
            "flags": {"bias-disable": "NO_PULL"},
            "values": {"slew-rate": "SLEW_{value}"},
        },
    }
    dts = DTS.replace(
        """                pins = "PA1";
                function = "scl";
                input-enable;
                drive-strength = <8>;""",
        """                pinmux = <0x0905>, <0x0a05>;
                bias-disable;
                slew-rate = <2>;""",
        1,
    )
    gen = generate(
        tmp_path, specs={"acme,pinctrl": spec("acme,pinctrl", data)}, dts=dts
    )
    pinctrl = instances(gen, "acme_pinctrl")
    assert (
        "PIN_STATE(dt_bus_default, PINMUX(0x905) | NO_PULL | SLEW_2, PINMUX(0xa05) | NO_PULL | "
        "SLEW_2);" in pinctrl
    )


def test_pin_controller_needs_one_pin_format():
    data = {**SPECS["acme,pinctrl"]}
    data["pinctrl"] = {**data["pinctrl"], "pinmux": "PINMUX({value})"}
    with pytest.raises(DtError, match="one of 'pin' and 'pinmux'"):
        spec("acme,pinctrl", data)
    data["pinctrl"] = {"define": "PIN_STATE"}
    with pytest.raises(DtError, match="one of 'pin' and 'pinmux'"):
        spec("acme,pinctrl", data)


def test_unused_pin_states_are_left_out(tmp_path):
    gen = generate(tmp_path)
    assert "PA2" not in body(gen)
    assert "unused_default" not in gen.header()
    gen = generate(tmp_path, bus='status = "disabled";')
    assert "PIN_STATE" not in body(gen)


def test_header_only_needs_class_types(tmp_path):
    header = generate(tmp_path).header()
    assert "extern const struct bus dt_bus;" in header
    assert "extern const struct sensor dt_sensor;" in header
    assert "extern const struct clk_ctrl acme_clk;" in header
    assert "extern const struct intc acme_intc;" in header
    assert "#include <bus.h>" in header


def test_no_tree_gives_empty_files():
    gen = dtmap.Generator(None, {name: spec(name) for name in SPECS}, set(ALL))
    gen.run()
    assert not body(gen)
    assert sorted(gen.instances()) == [
        "pbl/devicetree/instances/acme_bus.inc",
        "pbl/devicetree/instances/acme_pinctrl.inc",
        "pbl/devicetree/instances/acme_sensor.inc",
    ]
    assert "extern" not in gen.header()


def test_unlabelled_node_has_no_public_symbol(tmp_path):
    gen = generate(tmp_path, dts=DTS.replace("sensor: sensor@30", "sensor@30"))
    assert "dt_sensor" not in gen.header()
    assert "SENSOR_DT_DEFINE(dt_node_bus_2000_sensor_30," in body(gen)


def test_unlabelled_provider_fails(tmp_path):
    with pytest.raises(DtError, match="needs a label"):
        generate(tmp_path, dts=DTS.replace("bus: bus@2000", "bus@2000"))


def test_kconfig_off_drops_the_device(tmp_path):
    gen = generate(tmp_path, config=("CTRL", "PINCTRL", "BUS"))
    assert "SENSOR" not in body(gen)
    assert "dt_sensor" not in gen.header()
    assert "/bus@2000/sensor@30" in gen.unbound


def test_status_disabled_drops_the_device(tmp_path):
    gen = generate(tmp_path, sensor='status = "disabled";')
    assert "SENSOR" not in body(gen)
    assert not gen.unbound


def test_disabled_bus_drops_its_children(tmp_path):
    gen = generate(tmp_path, bus='status = "disabled";')
    assert "DEFINE" not in body(gen)


def test_missing_provider_driver_fails(tmp_path):
    with pytest.raises(DtError, match="no enabled driver"):
        generate(tmp_path, config=("PINCTRL", "BUS", "SENSOR"))


def test_provider_lacking_the_kind_fails(tmp_path):
    data = {**SPECS["acme,ctrl"], "class": ["intc"], "symbol": {"intc": "acme_intc"}}
    with pytest.raises(DtError, match="provides no 'clock'"):
        generate(tmp_path, specs={"acme,ctrl": spec("acme,ctrl", data)})


def test_default_used_when_absent(tmp_path):
    data = {**SPECS["acme,bus"], "args": [{"prop": "absent", "default": 100}]}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})
    assert "BUS_DT_DEFINE(dt_bus, 100);" in body(gen)


def test_missing_pin_state_takes_the_default(tmp_path):
    data = {**SPECS["acme,bus"], "args": [{"pinctrl": "sleep", "default": "nullptr"}]}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})
    assert "BUS_DT_DEFINE(dt_bus, nullptr);" in body(gen)


def test_required_arg_missing_fails(tmp_path):
    data = {**SPECS["acme,bus"], "args": [{"prop": "absent"}]}
    with pytest.raises(DtError, match="missing"):
        generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})


def ids_spec(tmp_path, values="#define HW_A 40\n#define HW_B 41\n"):
    (tmp_path / "binding.h").write_text(
        "#define ACME_CLK_A 0\n#define ACME_CLK_B 3\n#define ACME_X 9\n"
    )
    (tmp_path / "values.h").write_text(values)
    data = {
        **SPECS["acme,ctrl"],
        "ids": {
            "clock": {
                "cell": 0,
                "header": "binding.h",
                "prefix": "ACME_CLK_",
                "values": {"header": "values.h", "prefix": "HW_"},
            }
        },
    }
    return spec("acme,ctrl", data, tmp_path)


def test_ids_become_the_numbers_of_the_driver(tmp_path):
    gen = generate(tmp_path, specs={"acme,ctrl": ids_spec(tmp_path)})
    assert "CLK(&acme_clk, 41)" in body(gen)


def test_unknown_id_fails(tmp_path):
    dts = DTS.replace("<&ctrl 3>", "<&ctrl 2>")
    with pytest.raises(DtError, match="no ID 2"):
        generate(tmp_path, specs={"acme,ctrl": ids_spec(tmp_path)}, dts=dts)


def test_id_without_a_number_fails(tmp_path):
    with pytest.raises(DtError, match="lacks"):
        ids_spec(tmp_path, values="#define HW_A 40\n")


@pytest.mark.parametrize(
    "data",
    [
        {"compatible": "a,b"},
        {"compatible": "a,b", "config": "X", "typo": 1},
        {"compatible": "a,b", "config": "X", "class": "nope"},
        {"compatible": "a,b", "config": "X", "define": "D"},
        {"compatible": "a,b", "config": "X", "class": ["clk", "intc"], "define": "D"},
        {"compatible": "a,b", "config": "X", "class": "clk", "symbol": {"intc": "s"}},
        {
            "compatible": "a,b",
            "config": "X",
            "class": "clk",
            "define": "D",
            "args": [{"bogus": 1}],
        },
        {
            "compatible": "a,b",
            "config": "X",
            "class": "clk",
            "define": "D",
            "args": [{"reg": 0, "prop": "p"}],
        },
    ],
)
def test_bad_specs_are_rejected(data):
    with pytest.raises(DtError):
        spec("spec", data)


GPIO_PORT = {
    "compatible": "acme,gpio",
    "config": "CTRL",
    "class": ["gpio", "intc"],
    "define": "PORT_DEFINE",
    "symbol": {"gpio": "{sym}", "intc": "{sym}_intc"},
    "args": [{"reg": 0}],
}
GPIO_NODE = (
    '    gpio3: gpio@3000 {\n        compatible = "acme,gpio";\n'
    "        reg = <0x3000 0x100>;\n        gpio-controller;\n        #gpio-cells = <2>;\n"
    "        interrupt-controller;\n        #interrupt-cells = <1>;\n    };\n"
)


def test_one_node_several_class_objects(tmp_path):
    data = {
        **SPECS["acme,bus"],
        "args": [{"gpio": "scl"}, {"gpio": "sda", "default": "NONE"}],
    }
    dts = DTS.replace("    bus: bus@2000 {", GPIO_NODE + "    bus: bus@2000 {").replace(
        "clock-frequency = <400>;", "scl-gpios = <&gpio3 25 16>;"
    )
    gen = generate(
        tmp_path,
        specs={
            "acme,gpio": spec("acme,gpio", GPIO_PORT),
            "acme,bus": spec("acme,bus", data),
        },
        dts=dts,
    )
    assert "PORT_DEFINE(dt_gpio3, 0x3000);" in body(gen)
    assert "BUS_DT_DEFINE(dt_bus, PIN(&dt_gpio3, 25, 16), NONE);" in body(gen)
    assert "extern const struct port dt_gpio3;" in gen.header()
    assert "extern const struct intc dt_gpio3_intc;" in gen.header()


def test_reference_as_what_its_provider_gives(tmp_path):
    port = {**GPIO_PORT, "provides": {"psel": "PSEL({prop:acme,port}, {0})"}}
    data = {
        **SPECS["acme,bus"],
        "args": [
            {"gpio": "scl"},
            {"gpio": "scl", "as": "psel"},
            {"gpio": "sda", "as": "psel", "default": "NC"},
        ],
    }
    dts = DTS.replace(
        "    bus: bus@2000 {",
        GPIO_NODE.replace(
            "#gpio-cells = <2>;", "#gpio-cells = <2>;\n        acme,port = <2>;"
        )
        + "    bus: bus@2000 {",
    ).replace("clock-frequency = <400>;", "scl-gpios = <&gpio3 25 16>;")
    gen = generate(
        tmp_path,
        specs={
            "acme,gpio": spec("acme,gpio", port),
            "acme,bus": spec("acme,bus", data),
        },
        dts=dts,
    )
    assert "BUS_DT_DEFINE(dt_bus, PIN(&dt_gpio3, 25, 16), PSEL(2, 25), NC);" in body(
        gen
    )


def test_provider_property_must_exist(tmp_path):
    port = {**GPIO_PORT, "provides": {"psel": "PSEL({prop:acme,port}, {0})"}}
    data = {**SPECS["acme,bus"], "args": [{"gpio": "scl", "as": "psel"}]}
    dts = DTS.replace("    bus: bus@2000 {", GPIO_NODE + "    bus: bus@2000 {").replace(
        "clock-frequency = <400>;", "scl-gpios = <&gpio3 25 16>;"
    )
    with pytest.raises(DtError, match="has no 'acme,port'"):
        generate(
            tmp_path,
            specs={
                "acme,gpio": spec("acme,gpio", port),
                "acme,bus": spec("acme,bus", data),
            },
            dts=dts,
        )


@pytest.mark.parametrize(
    "symbol",
    [{"gpio": "{sym}"}, {"gpio": "{sym}", "intc": "fixed"}],
)
def test_several_class_objects_need_their_symbols(symbol):
    with pytest.raises(DtError):
        spec("spec", {**GPIO_PORT, "symbol": symbol})


def test_fixed_symbols_are_for_drivers_defining_their_devices():
    data = {"compatible": "a,b", "config": "X", "class": "clk", "symbol": "{sym}"}
    with pytest.raises(DtError, match="names what 'define' defines"):
        spec("spec", data)


def test_drivers_sharing_a_node(tmp_path):
    clk = {
        "compatible": "acme,ctrl",
        "config": "CTRL",
        "class": "clk",
        "define": "CLK_DEFINE",
        "symbol": "acme_clk",
        "args": [{"reg": 0}],
    }
    intc = {
        "compatible": "acme,ctrl",
        "config": "INTC",
        "class": "intc",
        "define": "INTC_DEFINE",
        "symbol": "acme_intc",
        "args": [{"reg": 0}],
    }
    specs = {"acme,ctrl": [spec("clk", clk), spec("intc", intc)]}
    for s in specs["acme,ctrl"]:
        s.file = f"acme_ctrl_{s.classes[0]}"
    gen = generate(tmp_path, config=(*ALL, "INTC"), specs=specs)
    assert "CLK_DEFINE(acme_clk, 0x1000);" in instances(gen, "acme_ctrl_clk")
    assert "INTC_DEFINE(acme_intc, 0x1000);" in instances(gen, "acme_ctrl_intc")
    assert "IRQ(&acme_intc, 7)" in instances(gen, "acme_bus")
    with pytest.raises(DtError, match="provides no 'irq'"):
        generate(tmp_path, specs=specs)


def test_drivers_sharing_a_node_need_their_own_classes(tmp_path):
    root = tmp_path / "src"
    (root / "drivers").mkdir(parents=True)
    (root / "drivers" / "clk.class.yaml").write_text(
        "class: clk\ntype: t\ninclude: c.h\n"
    )
    for name in ("a", "b"):
        (root / "drivers" / f"{name}.dtmap.yaml").write_text(
            "compatible: acme,x\nconfig: X\nclass: clk\n"
        )
    with pytest.raises(DtError, match="same class"):
        dtmap.load_specs(root)


PMIC_CLASSES = {
    "pmic": {
        "class": "pmic",
        "type": "struct pmic",
        "include": "pmic.h",
        "provides": {"pmic": "&{sym}"},
    },
    "regulator": {
        "class": "regulator",
        "type": "struct regulator",
        "include": "regulator.h",
    },
}
PMIC_SPECS = [
    {
        "compatible": "acme,pmic",
        "config": "PMIC",
        "class": "pmic",
        "define": "PMIC_DEFINE",
        "args": [{"parent": "bus"}, {"reg": 0}],
    },
    {
        "compatible": "acme,pmic",
        "config": "GPIO",
        "class": "gpio",
        "define": "PMIC_GPIO_DEFINE",
        "symbol": "{sym}_gpio",
        "args": [{"self": "pmic"}],
    },
    {
        "compatible": "acme,pmic",
        "config": "CHARGER",
        "class": "sensor",
        "define": "CHARGER_DEFINE",
        "symbol": "{sym}_charger",
        "args": [
            {"self": "pmic"},
            {"prop": "charge-current-microamp", "of": "monitored-battery"},
            {"prop": "acme,beta", "default": 3380},
        ],
    },
    {
        "compatible": "acme,pmic",
        "config": "REGULATOR",
        "class": "regulator",
        "define": "REG_DEFINE",
        "children": {
            "node": "regulators",
            "names": {"BUCK1": "RAIL_BUCK1", "LDO1": "RAIL_LDO1"},
        },
        "args": [
            {"string": "regulator-name"},
            {"parent": "pmic"},
            {"id": True},
            {"prop": "regulator-max-microvolt", "default": 0},
            {"flag": "regulator-always-on"},
        ],
    },
]
PMIC_DTS = DTS.replace(
    '            mount-matrix = "-1", "0";',
    '            mount-matrix = "-1", "0";\n        };\n'
    '        pmic: pmic@6b {\n            compatible = "acme,pmic";\n            reg = <0x6b>;\n'
    "            gpio-controller;\n            #gpio-cells = <2>;\n"
    "            monitored-battery = <&battery>;\n"
    "            regulators {\n"
    '                buck1: BUCK1 {\n                    regulator-name = "buck1";\n'
    "                    regulator-max-microvolt = <1800000>;\n                    regulator-always-on;\n                };\n"
    '                ldo1: LDO1 {\n                    regulator-name = "ldo1";\n                };\n'
    "            };",
).replace(
    "    ctrl: ctrl@1000 {",
    '    battery: battery {\n        compatible = "simple-battery";\n'
    "        charge-current-microamp = <190000>;\n    };\n    ctrl: ctrl@1000 {",
)


def pmic_generate(
    tmp_path, config=(*ALL, "PMIC", "GPIO", "CHARGER", "REGULATOR"), dts=PMIC_DTS
):
    classes = {**CLASSES, **PMIC_CLASSES}
    group = [dtmap.Spec(f"p{i}", s, classes) for i, s in enumerate(PMIC_SPECS)]
    for s in group:
        s.file = f"acme_pmic_{s.classes[0]}"
    return generate(tmp_path, config=config, specs={"acme,pmic": group}, dts=dts)


def test_functions_of_a_multi_function_device(tmp_path):
    gen = pmic_generate(tmp_path)
    assert "PMIC_DEFINE(dt_pmic, &dt_bus, 0x6b);" in instances(gen, "acme_pmic_pmic")
    assert "PMIC_GPIO_DEFINE(dt_pmic_gpio, &dt_pmic);" in instances(
        gen, "acme_pmic_gpio"
    )
    assert "CHARGER_DEFINE(dt_pmic_charger, &dt_pmic, 190000, 3380);" in instances(
        gen, "acme_pmic_sensor"
    )
    header = gen.header()
    assert "extern const struct port dt_pmic_gpio;" in header
    assert "extern const struct pmic dt_pmic;" in header


def test_children_matched_by_name(tmp_path):
    regs = instances(pmic_generate(tmp_path), "acme_pmic_regulator")
    assert 'REG_DEFINE(dt_buck1, "buck1", &dt_pmic, RAIL_BUCK1, 1800000, true);' in regs
    assert 'REG_DEFINE(dt_ldo1, "ldo1", &dt_pmic, RAIL_LDO1, 0, false);' in regs


def test_driver_bound_by_what_the_node_drives(tmp_path):
    specs = [
        spec("acme,bus"),
        spec(
            "acme,bus",
            {
                "compatible": "acme,bus",
                "config": "SENSOR",
                "class": "sensor",
                "define": "FOR_SENSOR_DEFINE",
                "symbol": "{sym}_for_sensor",
                "drives": "acme,sensor",
            },
        ),
        spec(
            "acme,bus",
            {
                "compatible": "acme,bus",
                "config": "SENSOR",
                "class": "sensor",
                "define": "FOR_OTHER_DEFINE",
                "symbol": "{sym}_for_other",
                "drives": ["acme,other"],
            },
        ),
    ]
    for i, s in enumerate(specs):
        s.file = f"acme_bus_{i}"
    gen = generate(tmp_path, specs={"acme,bus": specs})
    assert "FOR_SENSOR_DEFINE(dt_bus_for_sensor);" in instances(gen, "acme_bus_1")
    assert "FOR_OTHER_DEFINE" not in body(gen)


def test_driver_of_what_the_node_drives_goes_first(tmp_path):
    specs = [
        spec("acme,bus"),
        spec(
            "acme,bus",
            {
                "compatible": "acme,bus",
                "config": "SENSOR",
                "class": "bus",
                "define": "FOR_SENSOR_DEFINE",
                "drives": "acme,sensor",
            },
        ),
    ]
    for i, s in enumerate(specs):
        s.file = f"acme_bus_{i}"
    gen = generate(tmp_path, specs={"acme,bus": specs})
    assert "FOR_SENSOR_DEFINE(dt_bus);" in instances(gen, "acme_bus_1")
    assert "dt_bus" not in instances(gen, "acme_bus_0")


def test_child_reads_from_its_device(tmp_path):
    specs = [dict(s) for s in PMIC_SPECS]
    specs[-1]["args"] = [{"reg": 0, "up": True}, {"id": True}]
    classes = {**CLASSES, **PMIC_CLASSES}
    group = [dtmap.Spec(f"p{i}", s, classes) for i, s in enumerate(specs)]
    for s in group:
        s.file = f"acme_pmic_{s.classes[0]}"
    gen = generate(
        tmp_path,
        config=(*ALL, "PMIC", "GPIO", "CHARGER", "REGULATOR"),
        specs={"acme,pmic": group},
        dts=PMIC_DTS,
    )
    regs = instances(gen, "acme_pmic_regulator")
    assert "REG_DEFINE(dt_buck1, 0x6b, RAIL_BUCK1);" in regs


def test_unknown_child_fails(tmp_path):
    with pytest.raises(DtError, match="not one of"):
        pmic_generate(tmp_path, dts=PMIC_DTS.replace("ldo1: LDO1", "ldo9: LDO9"))


BATTERY_CLASS = {
    "class": "battery",
    "type": "struct battery",
    "include": "battery.h",
    "device": False,
    "provides": {"battery": "&{sym}"},
}
BATTERY_SPEC = {
    "compatible": "simple-battery",
    "config": "BATTERY",
    "class": "battery",
    "define": "BATTERY_DEFINE",
    "args": [
        {"prop": "charge-current-microamp"},
        {
            "prop": "ocv-capacity-table-0",
            "cells": 2,
            "item": "{{{0}, {1}}}",
            "optional": True,
        },
    ],
}
OCV_DTS = PMIC_DTS.replace(
    "charge-current-microamp = <190000>;",
    "charge-current-microamp = <190000>;\n"
    "        ocv-capacity-table-0 = <4200000 100>, <3700000 50>, <3300000 0>;",
)


def battery_generate(
    tmp_path, config=(*ALL, "PMIC", "CHARGER", "BATTERY"), dts=OCV_DTS
):
    classes = {**CLASSES, **PMIC_CLASSES, "battery": BATTERY_CLASS}
    charger = {
        **PMIC_SPECS[2],
        "args": [{"self": "pmic"}, {"phandle": "monitored-battery", "as": "battery"}],
    }
    group = [
        dtmap.Spec(f"p{i}", s, classes) for i, s in enumerate([PMIC_SPECS[0], charger])
    ]
    for s in group:
        s.file = f"acme_pmic_{s.classes[0]}"
    battery = dtmap.Spec("battery", BATTERY_SPEC, classes)
    return generate(
        tmp_path,
        config=config,
        specs={"acme,pmic": group, "simple-battery": [battery]},
        dts=dts,
    )


def test_phandle_refers_to_what_the_node_provides(tmp_path):
    gen = battery_generate(tmp_path)
    charger = instances(gen, "acme_pmic_sensor")
    assert "CHARGER_DEFINE(dt_pmic_charger, &dt_pmic, &dt_battery);" in charger
    # A battery is no device: nothing to bring up first
    assert "PBL_DEVICE_DEPENDS" not in charger


def test_prop_rows_become_items(tmp_path):
    gen = battery_generate(tmp_path)
    assert (
        "BATTERY_DEFINE(dt_battery, 190000, {4200000, 100}, {3700000, 50}, {3300000, 0});"
        in instances(gen, "simple_battery")
    )


def test_absent_prop_rows_end_the_arguments(tmp_path):
    gen = battery_generate(tmp_path, dts=PMIC_DTS)
    assert "BATTERY_DEFINE(dt_battery, 190000);" in instances(gen, "simple_battery")


def test_prop_rows_of_another_width_fail(tmp_path):
    dts = OCV_DTS.replace("<3300000 0>;", "<3300000>;")
    with pytest.raises(DtError, match="not rows of 2 cells"):
        battery_generate(tmp_path, dts=dts)


def test_phandle_to_a_node_without_driver_fails(tmp_path):
    with pytest.raises(DtError, match="has no enabled driver"):
        battery_generate(tmp_path, config=(*ALL, "PMIC", "CHARGER"))


def test_prop_rows_must_come_last():
    args = [{"prop": "table", "cells": 2, "item": "{0}"}, {"prop": "other"}]
    with pytest.raises(DtError, match="must come last"):
        dtmap.Spec("s", {**BATTERY_SPEC, "args": args}, {"battery": BATTERY_CLASS})


def test_ranges_translate_addresses(tmp_path):
    dts = DTS.replace(
        "    bus: bus@2000 {",
        "    soc {\n        #address-cells = <1>;\n        #size-cells = <1>;\n"
        "        ranges = <0x0 0x40000000 0x10000>;\n    bus: bus@2000 {",
    ).replace(
        "            %(sensor)s\n        };\n    };\n};",
        "            %(sensor)s\n        };\n    };\n    };\n};",
    )
    gen = generate(tmp_path, dts=dts)
    assert 'BUS_DT_DEFINE(dt_bus, "bus", 0x40002000,' in body(gen)
    assert "SENSOR_DT_DEFINE(dt_sensor, &dt_bus, 0x30," in body(gen)


def test_address_outside_ranges_fails(tmp_path):
    dts = DTS.replace(
        "    bus: bus@2000 {",
        "    soc {\n        #address-cells = <1>;\n        #size-cells = <1>;\n"
        "        ranges = <0x0 0x40000000 0x1000>;\n    bus: bus@2000 {",
    ).replace(
        "            %(sensor)s\n        };\n    };\n};",
        "            %(sensor)s\n        };\n    };\n    };\n};",
    )
    with pytest.raises(DtError, match="outside the ranges"):
        generate(tmp_path, dts=dts)


def test_interrupts_extended_and_names(tmp_path):
    dts = DTS.replace(
        "        interrupt-parent = <&ctrl>;\n        interrupts = <7>;\n        clocks = <&ctrl 3>;",
        '        interrupts-extended = <&ctrl 5>, <&ctrl 7>;\n        interrupt-names = "wake", "event";\n'
        '        clocks = <&ctrl 2>, <&ctrl 3>;\n        clock-names = "bus", "core";',
    )
    data = {**SPECS["acme,bus"], "args": [{"irq": "event"}, {"clock": "core"}]}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)
    assert "BUS_DT_DEFINE(dt_bus, IRQ(&acme_intc, 7), CLK(&acme_clk, 3));" in body(gen)
    data = {**SPECS["acme,bus"], "args": [{"clock": "nope"}]}
    with pytest.raises(DtError, match="no 'nope' in 'clock-names'"):
        generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)


def test_optional_named_interrupt_may_be_absent(tmp_path):
    data = {
        **SPECS["acme,bus"],
        "args": [{"irq": 0}, {"irq": "wakeup", "optional": True}],
    }
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})
    assert "BUS_DT_DEFINE(dt_bus, IRQ(&acme_intc, 7));" in body(gen)
    dts = DTS.replace(
        "        interrupt-parent = <&ctrl>;\n        interrupts = <7>;",
        '        interrupts-extended = <&ctrl 7>, <&ctrl 5>;\n        interrupt-names = "event", "wakeup";',
    )
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)
    assert "BUS_DT_DEFINE(dt_bus, IRQ(&acme_intc, 7), IRQ(&acme_intc, 5));" in body(gen)


def test_irq_a_node_may_lack(tmp_path):
    args = [
        {"irq": 0},
        {"irq": 1, "default": "NONE"},
        {"irq": "wake", "default": "NONE"},
    ]
    data = {**SPECS["acme,bus"], "args": args}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})
    assert "BUS_DT_DEFINE(dt_bus, IRQ(&acme_intc, 7), NONE, NONE);" in body(gen)
    data = {**SPECS["acme,bus"], "args": [{"irq": 1}]}
    with pytest.raises(DtError, match="no interrupt 1"):
        generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})


def test_irqs_list_every_interrupt(tmp_path):
    dts = DTS.replace(
        "        interrupt-parent = <&ctrl>;\n        interrupts = <7>;",
        "        interrupts-extended = <&ctrl 5>, <0>, <&ctrl 7>, <&ctrl 5>;",
    )
    args = [
        {"irqs": True, "item": "PARENT({sym}, {irq}, {mask})"},
        {"irqs": True, "default": "NONE"},
    ]
    data = {**SPECS["acme,bus"], "args": args}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)
    assert (
        "BUS_DT_DEFINE(dt_bus, PARENT(dt_bus, IRQ(&acme_intc, 5), 0x9) "
        "PARENT(dt_bus, IRQ(&acme_intc, 7), 0x4), IRQ(&acme_intc, 5), NONE, "
        "IRQ(&acme_intc, 7), IRQ(&acme_intc, 5));"
    ) in body(gen)
    data = {**SPECS["acme,bus"], "args": [{"irqs": True}]}
    with pytest.raises(DtError, match="needs 'default'"):
        generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)


def test_irqs_used_leave_the_others_empty(tmp_path):
    # Lines 2 and 3 are used, through a port passing its lines on and directly; the line of a
    # disabled node is not, nor that of a hog of the port
    dts = DTS.replace(
        "        interrupt-parent = <&ctrl>;\n        interrupts = <7>;",
        "        interrupts-extended = <&ctrl 5>, <0>, <&ctrl 7>, <&ctrl 5>, <&ctrl 9>;\n"
        "        interrupt-controller;\n        #interrupt-cells = <1>;",
    ).replace(
        "    bus: bus@2000 {",
        "    port: port {\n        interrupt-parent = <&bus>;\n        interrupt-controller;\n"
        "        #interrupt-cells = <2>;\n        gpio-controller;\n        #gpio-cells = <2>;\n"
        "        hog {\n            gpio-hog;\n            gpios = <6 0>;\n"
        "            output-low;\n        };\n"
        "    };\n"
        "    key {\n        gpios = <&port 2 0>;\n    };\n"
        '    led {\n        gpios = <&port 4 0>;\n        status = "disabled";\n    };\n'
        "    timer {\n        interrupt-parent = <&bus>;\n        interrupts = <3>;\n    };\n"
        "    bus: bus@2000 {",
    )
    args = [
        {"irqs": True, "item": "PARENT({sym}, {irq}, {mask})", "used": True},
        {"irqs": True, "default": "NONE", "used": True},
    ]
    data = {**SPECS["acme,bus"], "args": args}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)
    assert (
        "BUS_DT_DEFINE(dt_bus, PARENT(dt_bus, IRQ(&acme_intc, 7), 0x4) "
        "PARENT(dt_bus, IRQ(&acme_intc, 5), 0x8), NONE, NONE, IRQ(&acme_intc, 7), "
        "IRQ(&acme_intc, 5), NONE);"
    ) in body(gen)


def test_irqs_slots_and_compact(tmp_path):
    # Each line with an interrupt gets the next slot, and the compact list has them alone
    dts = DTS.replace(
        "        interrupt-parent = <&ctrl>;\n        interrupts = <7>;",
        "        interrupts-extended = <&ctrl 5>, <0>, <&ctrl 7>;",
    )
    args = [
        {"irqs": True, "slots": True, "default": "NO_SLOT", "wrap": "SLOTS"},
        {"irqs": True, "compact": True},
    ]
    data = {**SPECS["acme,bus"], "args": args}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)
    assert (
        "BUS_DT_DEFINE(dt_bus, SLOTS(0, NO_SLOT, 1), IRQ(&acme_intc, 5), IRQ(&acme_intc, 7));"
    ) in body(gen)


@pytest.mark.parametrize("spi_status, fails", [("disabled", False), ("okay", True)])
def test_one_function_per_shared_block(tmp_path, spi_status, fails):
    dts = tmp_path / "shared.dts"
    dts.write_text(
        "/dts-v1/;\n/ {\n    #address-cells = <1>;\n    #size-cells = <1>;\n"
        '    i2c0: i2c@40003000 { reg = <0x40003000 0x1000>; status = "okay"; };\n'
        f'    spi0: spi@40003000 {{ reg = <0x40003000 0x1000>; status = "{spi_status}"; }};\n}};\n'
    )
    result = subprocess.run(
        [dtc(), *dtmap.DTC_FLAGS, "-I", "dts", "-O", "dtb", "-o", os.devnull, str(dts)],
        capture_output=True,
        text=True,
        check=False,
    )
    assert ("unique_unit_address_if_enabled" in result.stderr) == fails


def test_kconfig_symbols(tmp_path):
    gen = generate(tmp_path, sensor='status = "disabled";')
    text = dtmap.kconfig_text(gen.tree, ["acme,bus", "acme,sensor", "acme,absent"])
    assert "config DT_HAS_ACME_BUS_ENABLED\n\tdef_bool y" in text
    assert "config DT_HAS_ACME_SENSOR_ENABLED\n\tdef_bool n" in text
    assert "config DT_HAS_ACME_ABSENT_ENABLED\n\tdef_bool n" in text
    assert "def_bool n" in dtmap.kconfig_text(None, ["acme,bus"])


PARTITIONS_DTS = """/dts-v1/;
/ {
    flash {
        partitions {
            compatible = "fixed-partitions";
            #address-cells = <1>;
            #size-cells = <1>;

            partition@0 {
                label = "safe-firmware";
                reg = <0x0 0x80000>;
            };

            partition@100000 {
                label = "firmware-slot-1";
                reg = <0x100000 0x100000>;
            };

            mfg-info@ff000 {
                reg = <0xff000 0x180>;
            };
        };
    };
};
"""


def compile_tree(tmp_path, text):
    path, dtb = tmp_path / "p.dts", tmp_path / "p.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)], check=True
    )
    return fdt.load(dtb)


def test_partitions_become_the_part_table(tmp_path):
    text = dtmap.partitions_header(compile_tree(tmp_path, PARTITIONS_DTS))
    assert "#define PART_SAFE_FIRMWARE_OFFSET 0x0000000" in text
    assert "#define PART_SAFE_FIRMWARE_SIZE   PBL_KIB(512)" in text
    assert "#define PART_FIRMWARE_SLOT_1_SIZE   PBL_MIB(1)" in text
    assert "#define PART_MFG_INFO_SIZE   0x180" in text
    assert (
        "PART_FIRMWARE_SLOT_1        PBL_FLASH_PARTITION(PART_FIRMWARE_SLOT_1)" in text
    )


def test_no_partitions_give_an_empty_table(tmp_path):
    assert "PART_" not in dtmap.partitions_header(None)
    disabled = PARTITIONS_DTS.replace(
        "    flash {", '    flash {\n        status = "disabled";'
    )
    assert "PART_" not in dtmap.partitions_header(compile_tree(tmp_path, disabled))


def test_partition_defined_twice_fails(tmp_path):
    text = PARTITIONS_DTS.replace('"firmware-slot-1"', '"safe-firmware"')
    with pytest.raises(DtError, match="defined twice"):
        dtmap.partitions_header(compile_tree(tmp_path, text))


TWO_FLASHES_DTS = """/dts-v1/;
/ {
    internal: flash-a {
        partitions {
            compatible = "fixed-partitions";
            #address-cells = <1>;
            #size-cells = <1>;

            partition@8000 {
                label = "code";
                reg = <0x8000 0xf8000>;
            };
        };
    };

    external: flash-b {
        partitions {
            compatible = "fixed-partitions";
            #address-cells = <1>;
            #size-cells = <1>;

            partition@100000 {
                label = "filesystem";
                reg = <0x100000 0x100000>;
            };

            partition@0 {
                label = "mfg-info";
                reg = <0x0 0x1000>;
            };
        };
    };
};
"""


def test_partitions_of_every_flash(tmp_path):
    parts = dtmap.partitions(compile_tree(tmp_path, TWO_FLASHES_DTS))
    assert parts == {
        "code": (0x8000, 0xF8000),
        "filesystem": (0x100000, 0x100000),
        "mfg-info": (0x0, 0x1000),
    }


def test_part_table_is_the_flash_role_one_sorted(tmp_path):
    path, dtb = tmp_path / "p.dts", tmp_path / "p.dtb"
    path.write_text(TWO_FLASHES_DTS)
    subprocess.run([dtc(), "-q", "-@", "-o", str(dtb), str(path)], check=True)
    text = dtmap.partitions_header(fdt.load(dtb), "external")
    assert "PART_CODE" not in text
    assert text.index("PART_MFG_INFO_OFFSET") < text.index("PART_FILESYSTEM_OFFSET")


def test_several_flashes_need_the_flash_role(tmp_path):
    with pytest.raises(DtError, match="no flash role"):
        dtmap.partitions_header(compile_tree(tmp_path, TWO_FLASHES_DTS))


def test_label_on_two_flashes_fails(tmp_path):
    text = TWO_FLASHES_DTS.replace('"filesystem"', '"code"')
    with pytest.raises(DtError, match="defined twice"):
        dtmap.partitions(compile_tree(tmp_path, text))


def test_kconfig_has_partition_holds_without_a_tree(tmp_path, monkeypatch):
    import kconfigfunctions

    monkeypatch.setenv("DT_BUILD_DIR", str(tmp_path / "none"))
    assert kconfigfunctions.has_partition(None, None, "cd") == "y"
    assert kconfigfunctions.dt_has_partition(None, None, "cd") == "n"


def test_kconfig_functions_read_the_partitions(tmp_path, monkeypatch):
    import kconfigfunctions

    path = tmp_path / "board.dts"
    path.write_text(TWO_FLASHES_DTS)
    subprocess.run(
        [
            dtc(),
            "-q",
            "-I",
            "dts",
            "-O",
            "dtb",
            "-o",
            str(tmp_path / "board.dtb"),
            str(path),
        ],
        check=True,
    )
    monkeypatch.setenv("DT_BUILD_DIR", str(tmp_path))
    assert kconfigfunctions.dt_has_partition(None, None, "code") == "y"
    assert kconfigfunctions.dt_partition_offset(None, None, "code") == "0x8000"
    assert kconfigfunctions.dt_partition_size(None, None, "code") == "0xf8000"
    assert kconfigfunctions.dt_has_partition(None, None, "cd") == "n"
    assert kconfigfunctions.dt_partition_offset(None, None, "cd") == "0x0"
    monkeypatch.setenv("DT_BUILD_DIR", str(tmp_path / "none"))
    assert kconfigfunctions.dt_has_partition(None, None, "code") == "n"


IDLE_STATES_DTS = """/dts-v1/;
/ {
    cpus {
        #address-cells = <1>;
        #size-cells = <0>;

        cpu@0 {
            compatible = "arm,cortex-m33";
            device_type = "cpu";
            reg = <0>;
            cpu-idle-states = <&deepsleep>;
        };

        idle-states {
            deepsleep: cpu-sleep-0 {
                compatible = "arm,idle-state";
                entry-latency-us = <200>;
                exit-latency-us = <500>;
                min-residency-us = <10000>;
            };
        };
    };
};
"""


def compile_tree_with_labels(tmp_path, text):
    path, dtb = tmp_path / "p.dts", tmp_path / "p.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    return fdt.load(dtb)


def test_idle_states_become_their_latencies(tmp_path):
    text = dtmap.idle_states_header(compile_tree_with_labels(tmp_path, IDLE_STATES_DTS))
    assert "#define PBL_DT_IDLE_STATE_DEEPSLEEP_ENTRY_LATENCY_US 200U" in text
    assert "#define PBL_DT_IDLE_STATE_DEEPSLEEP_EXIT_LATENCY_US 500U" in text
    assert "#define PBL_DT_IDLE_STATE_DEEPSLEEP_MIN_RESIDENCY_US 10000U" in text


RESERVED_MEMORY_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    reserved-memory {
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;
        ipc: memory@2007fe00 {
            reg = <0x2007fe00 0x200>;
        };
        fb: framebuffer@60000000 {
            reg = <0x60000000 0x56000>;
        };
        off: memory@70000000 {
            reg = <0x70000000 0x1000>;
            status = "disabled";
        };
    };
};
"""


def test_reserved_memory_becomes_a_table(tmp_path):
    text = dtmap.reserved_memory_header(
        compile_tree_with_labels(tmp_path, RESERVED_MEMORY_DTS)
    )
    assert "fn(0x2007fe00U, 0x200U)" in text
    assert "fn(0x60000000U, 0x56000U)" in text
    assert "0x70000000" not in text


def test_no_reserved_memory_gives_an_empty_table():
    text = dtmap.reserved_memory_header(None)
    assert "#define PBL_DT_RESERVED_MEMORY_FOREACH(fn)\n" in text


def test_no_idle_states_give_an_empty_header(tmp_path):
    assert "PBL_DT_IDLE_STATE_" not in dtmap.idle_states_header(None)


def test_idle_state_without_a_label_fails(tmp_path):
    text = IDLE_STATES_DTS.replace("deepsleep: cpu-sleep-0", "cpu-sleep-0").replace(
        "cpu-idle-states = <&deepsleep>;", ""
    )
    with pytest.raises(DtError, match="needs a label"):
        dtmap.idle_states_header(compile_tree_with_labels(tmp_path, text))


LIST_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    ctrl: ctrl@1000 {
        compatible = "acme,ctrl";
        reg = <0x1000 0x100>;
    };

    mem: mem@2000 {
        compatible = "acme,mem";
        reg = <0x2000 0x100>, <0x80000000 0x2000000>;
        reg-names = "regs", "window";
        #address-cells = <1>;
        #size-cells = <0>;

        flash: flash@0 {
            compatible = "acme,flash";
            reg = <0>;
            spi-max-frequency = <8000000>;

            otp {
                compatible = "user-otp";

                nvmem-layout {
                    compatible = "fixed-layout";
                    #address-cells = <1>;
                    #size-cells = <1>;

                    serial-number@20 {
                        reg = <0x20 0x20>;
                    };

                    soc-config@800 {
                        reg = <0x800 0x100>;
                    };
                };
            };
        };
    };
};
"""

LIST_SPECS = {
    "acme,mem": {
        "compatible": "acme,mem",
        "config": "MEM",
        "class": "bus",
        "define": "MEM_DEFINE",
        "args": [
            {"reg": "regs"},
            {"reg": "window"},
            {"size": "window"},
            {"prop": "spi-max-frequency", "child": 0},
        ],
    },
    "acme,flash": {
        "compatible": "acme,flash",
        "config": "FLASH",
        "class": "sensor",
        "define": "FLASH_DEFINE",
        "args": [
            {"parent": "bus"},
            {
                "list": ["user-otp", "fixed-layout"],
                "item": 'CELL("{name}", {0:#x}, {1})',
                "default": [],
            },
        ],
    },
}


def list_generate(tmp_path, text=LIST_DTS):
    path, dtb = tmp_path / "l.dts", tmp_path / "l.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {name: spec(name) for name in ("acme,ctrl",)}
    loaded.update({name: spec(name, data) for name, data in LIST_SPECS.items()})
    gen = dtmap.Generator(fdt.load(dtb), loaded, {"CTRL", "MEM", "FLASH"})
    gen.run()
    return gen


def test_reg_sizes_and_child_properties(tmp_path):
    gen = list_generate(tmp_path)
    assert "MEM_DEFINE(dt_mem, 0x2000, 0x80000000, 0x2000000, 8000000);" in body(gen)


def test_child_by_its_name_without_unit_address(tmp_path):
    arg = LIST_SPECS["acme,mem"]["args"][3]
    arg["child"] = "flash"
    try:
        gen = list_generate(tmp_path)
    finally:
        arg["child"] = 0
    assert "MEM_DEFINE(dt_mem, 0x2000, 0x80000000, 0x2000000, 8000000);" in body(gen)


def test_children_become_a_list(tmp_path):
    gen = list_generate(tmp_path)
    assert (
        'FLASH_DEFINE(dt_flash, &dt_mem, CELL("serial-number", 0x20, 32), '
        'CELL("soc-config", 0x800, 256));'
    ) in body(gen)
    assert "otp" not in gen.header()


def test_list_items_read_from_each_child(tmp_path):
    text = LIST_DTS.replace(
        "    ctrl: ctrl@1000 {",
        """    keys: keys {
        compatible = "acme,keys";

        key-a {
            label = "A";
            linux,code = <30>;
            debounce-interval = <40>;
            pair = <3 7>;
        };

        key-b {
            label = "B";
            linux,code = <48>;
        };

        key-d {
            label = "D";
            linux,code = <32>;
            pair = <3>;
        };

        key-c {
            label = "C";
            linux,code = <46>;
            status = "disabled";
        };
    };

    ctrl: ctrl@1000 {""",
    )
    path, dtb = tmp_path / "k.dts", tmp_path / "k.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    keys = {
        "compatible": "acme,keys",
        "config": "KEYS",
        "class": "sensor",
        "define": "KEYS_DEFINE",
        "args": [
            {"name": True},
            {
                "list": [],
                "item": {
                    "define": "KEY",
                    "args": [
                        {"string": "label"},
                        {"prop": "linux,code"},
                        {"prop": "debounce-interval", "default": 5},
                        {"prop": "pair", "index": 1, "default": 0},
                    ],
                },
            },
        ],
    }
    gen = dtmap.Generator(
        fdt.load(dtb), {"acme,keys": spec("acme,keys", keys)}, {"KEYS"}
    )
    gen.run()
    assert (
        'KEYS_DEFINE(dt_keys, "keys", KEY("A", 30, 40, 7), KEY("B", 48, 5, 0), '
        'KEY("D", 32, 5, 0));' in body(gen)
    )


def test_list_item_arguments_are_checked():
    data = {
        "compatible": "acme,keys",
        "config": "KEYS",
        "class": "sensor",
        "define": "KEYS_DEFINE",
        "args": [{"list": [], "item": {"define": "KEY", "args": [{"bogus": 1}]}}],
    }
    with pytest.raises(DtError, match="argument"):
        spec("acme,keys", data)


def test_empty_list_ends_the_arguments(tmp_path):
    text = LIST_DTS.replace('compatible = "user-otp";', 'compatible = "factory-otp";')
    gen = list_generate(tmp_path, text)
    assert "FLASH_DEFINE(dt_flash, &dt_mem);" in body(gen)


def test_absent_optional_argument_ends_the_arguments(tmp_path):
    specs = {
        "acme,mem": spec(
            "acme,mem",
            {
                **LIST_SPECS["acme,mem"],
                "args": [{"reg": "regs"}, {"dma": "rx", "optional": True}],
            },
        )
    }
    path, dtb = tmp_path / "o.dts", tmp_path / "o.dtb"
    path.write_text(LIST_DTS)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {"acme,ctrl": spec("acme,ctrl"), **specs}
    gen = dtmap.Generator(fdt.load(dtb), loaded, {"CTRL", "MEM"})
    gen.run()
    assert "MEM_DEFINE(dt_mem, 0x2000);" in body(gen)


def test_optional_arguments_come_last():
    data = {
        **LIST_SPECS["acme,mem"],
        "args": [{"dma": "rx", "optional": True}, {"reg": 0}],
    }
    with pytest.raises(DtError, match="must come last"):
        spec("acme,mem", data)


GRAPH_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    gpio: gpio@1000 {
        compatible = "acme,port";
        reg = <0x1000 0x100>;
        gpio-controller;
        #gpio-cells = <2>;
    };

    timer@3000 {
        compatible = "acme,timer";
        reg = <0x3000 0x100>;

        tpwm: pwm {
            compatible = "acme,timer-pwm";
            #pwm-cells = <3>;
        };
    };

    vdd: regulator-vdd {
        compatible = "regulator-fixed";
        regulator-name = "vdd";
        gpios = <&gpio 4 0>;
        enable-active-high;
    };

    lcdc: lcdc@4000 {
        compatible = "acme,lcdc";
        reg = <0x4000 0x100>;

        port {
            lcdc_out: endpoint {
                remote-endpoint = <&panel_in>;
            };
        };
    };

    panel: panel {
        compatible = "acme,panel";
        vdd-supply = <&vdd>;
        pwms = <&tpwm 0 16666667 1>;
        rotation = <180>;

        port {
            panel_in: endpoint {
                remote-endpoint = <&lcdc_out>;
            };
        };
    };
};
"""

GRAPH_CLASSES = {
    **CLASSES,
    "pwm": {
        "class": "pwm",
        "type": "struct pwm",
        "include": "pwm.h",
        "provides": {"pwm": "PWM(&{sym}, {0}, {1}, {2})"},
    },
    "regulator": {
        "class": "regulator",
        "type": "struct reg",
        "include": "reg.h",
        "provides": {"regulator": "&{sym}"},
    },
    "panel": {
        "class": "panel",
        "type": "struct panel",
        "include": "panel.h",
        "provides": {"panel": "&{sym}"},
    },
    "display": {"class": "display", "type": "struct display", "include": "display.h"},
    "port": {
        "class": "port",
        "type": "struct port",
        "include": "port.h",
        "provides": {"gpio": "PIN(&{sym}, {0}, {1})", "gpio-controller": "&{sym}"},
    },
}

GRAPH_SPECS = {
    "acme,port": {
        "compatible": "acme,port",
        "config": "PORT",
        "class": "port",
        "define": "PORT_DEFINE",
    },
    "acme,timer-pwm": {
        "compatible": "acme,timer-pwm",
        "config": "TPWM",
        "class": "pwm",
        "define": "TPWM_DEFINE",
        "args": [{"reg": 0, "up": True}],
    },
    "regulator-fixed": {
        "compatible": "regulator-fixed",
        "config": "FIXED",
        "class": "regulator",
        "define": "FIXED_DEFINE",
        "args": [{"gpio": ""}, {"flag": "enable-active-high"}],
    },
    "acme,panel": {
        "compatible": "acme,panel",
        "config": "PANEL",
        "class": "panel",
        "define": "PANEL_DEFINE",
        "provides": {"width": "200", "height": "228"},
        "args": [{"supply": "vdd"}, {"pwm": 0}],
    },
    "acme,lcdc": {
        "compatible": "acme,lcdc",
        "config": "LCDC",
        "class": "display",
        "define": "LCDC_DEFINE",
        "args": [
            {"reg": 0},
            {"self": "panel", "remote": 0},
            {"self": "width", "remote": 0},
            {"prop": "rotation", "remote": 0, "default": 0},
        ],
    },
}


def graph_generate(tmp_path, text=GRAPH_DTS):
    path, dtb = tmp_path / "g.dts", tmp_path / "g.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {
        name: dtmap.Spec(name, data, GRAPH_CLASSES)
        for name, data in GRAPH_SPECS.items()
    }
    config = {spec["config"] for spec in GRAPH_SPECS.values()}
    gen = dtmap.Generator(fdt.load(dtb), loaded, config)
    gen.run()
    return gen


def test_graph_supplies_and_pwms(tmp_path):
    out = body(graph_generate(tmp_path))
    assert "LCDC_DEFINE(dt_lcdc, 0x4000, &dt_panel, 200, 180);" in out
    assert "PANEL_DEFINE(dt_panel, &dt_vdd, PWM(&dt_tpwm, 0, 16666667, 1));" in out
    assert "FIXED_DEFINE(dt_vdd, PIN(&dt_gpio, 4, 0), true);" in out


def test_function_of_a_block(tmp_path):
    out = body(graph_generate(tmp_path))
    assert "TPWM_DEFINE(dt_tpwm, 0x3000);" in out


def test_disabled_remote_fails(tmp_path):
    text = GRAPH_DTS.replace(
        'compatible = "acme,panel";',
        'compatible = "acme,panel";\n        status = "disabled";',
    )
    with pytest.raises(DtError, match="is disabled"):
        graph_generate(tmp_path, text)


@pytest.mark.parametrize(
    ("cs_gpios", "expected"),
    [
        ("<&gpio 1 0>, <&gpio 2 1>", "PIN(&dt_gpio, 1, 0), PIN(&dt_gpio, 2, 1)"),
        # A 0 phandle leaves a chip select without a GPIO
        (
            "<&gpio 1 0>, <0>, <&gpio 2 1>",
            "PIN(&dt_gpio, 1, 0), NO_PIN, PIN(&dt_gpio, 2, 1)",
        ),
    ],
)
def test_flags_and_all_gpios(tmp_path, cs_gpios, expected):
    specs = dict(GRAPH_SPECS)
    specs["acme,lcdc"] = {
        "compatible": "acme,lcdc",
        "config": "LCDC",
        "class": "display",
        "define": "LCDC_DEFINE",
        "args": [
            {
                "flags": {
                    "spi-cs-high": "CS_HIGH",
                    "spi-cpha": "CPHA",
                    "spi-lsb-first": "LSB",
                }
            },
            {"gpio": "cs", "all": True, "optional": True},
        ],
    }
    text = GRAPH_DTS.replace(
        'compatible = "acme,lcdc";',
        'compatible = "acme,lcdc";\n        spi-cs-high;\n        spi-lsb-first;\n'
        f"        cs-gpios = {cs_gpios};",
    )
    path, dtb = tmp_path / "f.dts", tmp_path / "f.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {
        name: dtmap.Spec(name, data, GRAPH_CLASSES) for name, data in specs.items()
    }
    gen = dtmap.Generator(fdt.load(dtb), loaded, {s["config"] for s in specs.values()})
    gen.run()
    assert f"LCDC_DEFINE(dt_lcdc, CS_HIGH | LSB, {expected});" in body(gen)


def generate_lcdc(tmp_path, args, props):
    specs = dict(GRAPH_SPECS)
    specs["acme,lcdc"] = {
        "compatible": "acme,lcdc",
        "config": "LCDC",
        "class": "display",
        "define": "LCDC_DEFINE",
        "args": args,
    }
    text = GRAPH_DTS.replace(
        'compatible = "acme,lcdc";',
        'compatible = "acme,lcdc";\n' + "".join(f"        {p}\n" for p in props),
    )
    path, dtb = tmp_path / "f.dts", tmp_path / "f.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {
        name: dtmap.Spec(name, data, GRAPH_CLASSES) for name, data in specs.items()
    }
    gen = dtmap.Generator(fdt.load(dtb), loaded, {s["config"] for s in specs.values()})
    gen.run()
    return gen


def test_singular_gpio_and_sized_prop(tmp_path):
    gen = generate_lcdc(
        tmp_path,
        [{"gpio": "pendown"}, {"prop": "acme,x-max", "bits": 16}],
        ["pendown-gpio = <&gpio 3 1>;", "acme,x-max = /bits/ 16 <3850>;"],
    )
    assert "LCDC_DEFINE(dt_lcdc, PIN(&dt_gpio, 3, 1), 3850);" in body(gen)


def test_singular_and_plural_gpio_fails(tmp_path):
    with pytest.raises(DtError, match="both 'pendown-gpios' and 'pendown-gpio'"):
        generate_lcdc(
            tmp_path,
            [{"gpio": "pendown"}],
            ["pendown-gpios = <&gpio 3 1>;", "pendown-gpio = <&gpio 4 1>;"],
        )


def test_sized_prop_of_another_width_fails(tmp_path):
    for value in ("<3850>", "/bits/ 16 <300 3850>"):
        with pytest.raises(DtError, match="is not one value of 16 bits"):
            generate_lcdc(
                tmp_path,
                [{"prop": "acme,x-max", "bits": 16}],
                [f"acme,x-max = {value};"],
            )


def test_sized_prop_missing_takes_its_default(tmp_path):
    gen = generate_lcdc(
        tmp_path, [{"prop": "acme,x-max", "bits": 16, "default": 4095}], []
    )
    assert "LCDC_DEFINE(dt_lcdc, 4095);" in body(gen)


def test_sized_prop_is_a_single_value():
    for arg in (
        {"prop": "acme,x-max", "bits": 16, "index": 0},
        {"prop": "acme,x-max", "bits": 16, "item": "{}"},
        {"string": "acme,x-max", "bits": 16},
    ):
        data = {**SPECS["acme,bus"], "args": [arg]}
        with pytest.raises(DtError, match="'bits' is of a 'prop' of a single value"):
            spec("acme,bus", data)


def test_spec_provides_of_a_driver_defined_device(tmp_path):
    specs = dict(GRAPH_SPECS)
    specs["acme,osc"] = {
        "compatible": "acme,osc",
        "config": "OSC",
        "class": "clk",
        "symbol": "acme_osc",
        "header": "acme/osc.h",
        "provides": {"clock": "CLK(&{sym}, OSC_ID)"},
    }
    specs["acme,timer-pwm"] = {
        **GRAPH_SPECS["acme,timer-pwm"],
        "args": [{"reg": 0, "up": True}, {"clock": 0, "up": True}],
    }
    text = GRAPH_DTS.replace(
        "    timer@3000 {",
        '    clock-osc {\n        compatible = "acme,osc";\n        #clock-cells = <0>;\n    };\n\n'
        "    timer@3000 {",
    ).replace(
        'compatible = "acme,timer";',
        'compatible = "acme,timer";\n        clocks = <&{osc}>;',
    )
    text = text.replace("clock-osc {", "osc: clock-osc {").replace("&{osc}", "&osc")
    path, dtb = tmp_path / "p.dts", tmp_path / "p.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {
        name: dtmap.Spec(name, data, GRAPH_CLASSES) for name, data in specs.items()
    }
    gen = dtmap.Generator(fdt.load(dtb), loaded, {s["config"] for s in specs.values()})
    gen.run()
    assert "TPWM_DEFINE(dt_tpwm, 0x3000, CLK(&acme_osc, OSC_ID));" in body(gen)
    assert "acme/osc.h" in instances(gen, "acme_timer_pwm")


CHILD_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    leds@1000 {
        compatible = "acme,leds";
        reg = <0x1000 0x100>;

        status_led: multi-led {
        };
    };

    backlight {
        compatible = "acme,backlight";
        leds = <&status_led>;
    };
};
"""


def test_children_are_providers(tmp_path):
    path, dtb = tmp_path / "c.dts", tmp_path / "c.dtb"
    path.write_text(CHILD_DTS)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    specs = {
        "acme,leds": spec(
            "acme,leds",
            {
                "compatible": "acme,leds",
                "config": "LEDS",
                "class": "bus",
                "define": "LED_DEFINE",
                "children": {"names": {"multi-led": 0}},
                "args": [{"reg": 0, "up": True}],
            },
        ),
        "acme,backlight": spec(
            "acme,backlight",
            {
                "compatible": "acme,backlight",
                "config": "BACKLIGHT",
                "class": "sensor",
                "define": "BACKLIGHT_DEFINE",
                "args": [{"self": "bus", "of": "leds"}],
            },
        ),
    }
    gen = dtmap.Generator(fdt.load(dtb), specs, {"LEDS", "BACKLIGHT"})
    gen.run()
    assert "LED_DEFINE(dt_status_led, 0x1000);" in body(gen)
    assert "BACKLIGHT_DEFINE(dt_node_backlight, &dt_status_led);" in body(gen)


def test_children_with_a_property(tmp_path):
    path, dtb = tmp_path / "c.dts", tmp_path / "c.dtb"
    path.write_text(
        """
/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    pinctrl: pinctrl@1000 {
        compatible = "acme,pinctrl";
        #address-cells = <1>;
        #size-cells = <1>;
        ranges = <0 0x1000 0x800>;
        gpioa: gpio@0 {
            gpio-controller;
            #gpio-cells = <2>;
            reg = <0x0 0x400>;
        };
        gpiob: gpio@400 {
            gpio-controller;
            #gpio-cells = <2>;
            reg = <0x400 0x400>;
        };
        uart_default: uart-0 {
        };
    };
    sensor {
        compatible = "acme,sensor";
        enable-gpios = <&gpiob 3 0>;
    };
};
"""
    )
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    specs = {
        "acme,pinctrl": spec(
            "acme,pinctrl",
            {
                "compatible": "acme,pinctrl",
                "config": "GPIO",
                "class": "gpio",
                "define": "PORT_DEFINE",
                "children": {"property": "gpio-controller"},
                "args": [{"name": True}, {"reg": 0}],
            },
        ),
        "acme,sensor": spec(
            "acme,sensor",
            {
                "compatible": "acme,sensor",
                "config": "SENSOR",
                "class": "sensor",
                "define": "SENSOR_DEFINE",
                "args": [{"gpio": "enable"}],
            },
        ),
    }
    gen = dtmap.Generator(fdt.load(dtb), specs, {"GPIO", "SENSOR"})
    gen.run()
    ports = instances(gen, "acme_pinctrl")
    assert 'PORT_DEFINE(dt_gpioa, "gpioa", 0x1000);' in ports
    assert 'PORT_DEFINE(dt_gpiob, "gpiob", 0x1400);' in ports
    assert "uart" not in ports
    assert "SENSOR_DEFINE(dt_node_sensor, PIN(&dt_gpiob, 3, 0));" in body(gen)


def test_children_need_names_or_a_property():
    data = {
        "compatible": "a,b",
        "config": "X",
        "class": "gpio",
        "define": "D",
        "children": {"names": {"a": 0}, "property": "p"},
    }
    with pytest.raises(DtError, match="one of 'names' and 'property'"):
        spec("a,b", data)
    data["children"] = {"node": "x"}
    with pytest.raises(DtError, match="one of 'names' and 'property'"):
        spec("a,b", data)


GPIO_SPEC = {
    "compatible": "acme,gpio",
    "config": "GPIO",
    "class": "gpio",
    "define": "GPIO_DEFINE",
    "args": [],
}
GPIO_DTS = DTS.replace(
    "    ctrl: ctrl@1000 {",
    '    gpio: gpio@900 {\n        compatible = "acme,gpio";\n        reg = <0x900 0x100>;\n'
    "        #gpio-cells = <2>;\n    };\n    ctrl: ctrl@1000 {",
)


def sensor_generate(tmp_path, args, sensor="", dts=GPIO_DTS, extra=None, config=ALL):
    specs = {
        "acme,gpio": spec("acme,gpio", GPIO_SPEC),
        "acme,sensor": spec("acme,sensor", {**SPECS["acme,sensor"], "args": args}),
        **(extra or {}),
    }
    return generate(
        tmp_path, config=(*config, "GPIO"), sensor=sensor, specs=specs, dts=dts
    )


@pytest.mark.parametrize(
    "dts",
    [
        DTS.replace("bus: bus@2000", "bus: abus: bus@2000"),
        DTS + "abus: &bus { };\n",
    ],
    ids=["inline", "reference"],
)
def test_labels_of_a_node_are_aliases_of_the_first_sorted(tmp_path, dts):
    gen = generate(tmp_path, dts=dts)
    assert 'BUS_DT_DEFINE(dt_abus, "abus",' in body(gen)
    assert "SENSOR_DT_DEFINE(dt_sensor, &dt_abus," in body(gen)
    header = gen.header()
    assert "extern const struct bus dt_abus;" in header
    assert "#define dt_bus dt_abus" in header
    assert "extern const struct bus dt_bus;" not in header


def test_labels_of_a_pin_state_are_aliases(tmp_path):
    dts = DTS.replace("bus_default: state", "bus_default: bus_active: state")
    gen = generate(tmp_path, dts=dts)
    assert "PIN_STATE(dt_bus_active, " in body(gen)
    assert "#define dt_bus_default dt_bus_active" in gen.header()


def test_class_symbols_of_every_label(tmp_path):
    data = {
        **SPECS["acme,bus"],
        "class": ["bus", "sensor"],
        "symbol": {"bus": "{sym}", "sensor": "{sym}_sensor"},
        "args": [],
    }
    dts = DTS.replace("bus: bus@2000", "bus: abus: bus@2000")
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)
    assert "#define dt_bus dt_abus\n" in gen.header()
    assert "#define dt_bus_sensor dt_abus_sensor\n" in gen.header()


@pytest.mark.parametrize(
    "arg, value",
    [
        ({"gpio": "reset"}, "PIN(&dt_gpio, 9, 0)"),
        ({"clock": 0}, "CLK(&acme_clk, 5)"),
        ({"irq": 0}, "IRQ(&acme_intc, 4)"),
    ],
)
def test_references_are_read_from_the_redirected_node(tmp_path, arg, value):
    sensor = (
        "reset-gpios = <&gpio 1 0>; clocks = <&ctrl 2>;\n"
        "sub { reset-gpios = <&gpio 9 0>; clocks = <&ctrl 5>;\n"
        "interrupts-extended = <&ctrl 4>; };"
    )
    gen = sensor_generate(tmp_path, [{**arg, "child": "sub"}], sensor)
    assert f"SENSOR_DT_DEFINE(dt_sensor, {value});" in body(gen)


def test_references_of_a_redirected_node_alone(tmp_path):
    sensor = "sub { reset-gpios = <&gpio 9 0>; };"
    gen = sensor_generate(tmp_path, [{"gpio": "reset", "child": "sub"}], sensor)
    assert "SENSOR_DT_DEFINE(dt_sensor, PIN(&dt_gpio, 9, 0));" in body(gen)


def test_registers_of_a_disabled_child(tmp_path):
    # Its registers are there all the same; what else it has is not
    sensor = (
        "#address-cells = <1>; #size-cells = <0>;\n"
        'port@40 { reg = <0x40>; clocks = <&ctrl 5>; status = "disabled"; };'
    )
    args = [
        {"reg": 0, "child": "port"},
        {"clock": 0, "child": "port", "optional": True},
    ]
    gen = sensor_generate(tmp_path, args, sensor)
    assert "SENSOR_DT_DEFINE(dt_sensor, 0x40);" in body(gen)


MEMORY_DTS = DTS.replace(
    "    ctrl: ctrl@1000 {",
    """    reserved-memory {
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;
        fb: framebuffer@60000000 {
            reg = <0x60000000 0x1000>;
        };
        ipc: memory@20000000 {
            reg = <0x20000000 0x100>;
        };
    };
    memc@3000 {
        compatible = "acme,memc";
        reg = <0x3000 0x100>, <0x60000000 0x100000>;
        #address-cells = <1>;
        #size-cells = <0>;
        psram: psram@0 {
            compatible = "acme,ram";
            reg = <0>;
        };
    };
    ctrl: ctrl@1000 {""",
)
RAM_CLASS = {
    "class": "ram",
    "type": "struct ram",
    "include": "ram.h",
    "provides": {"ram": "&{sym}"},
}
RAM_SPEC = {
    "compatible": "acme,ram",
    "config": "RAM",
    "class": "ram",
    "define": "RAM_DEFINE",
    "args": [{"name": True}],
}


def memory_generate(tmp_path, region, config=(*ALL, "RAM")):
    classes = {**CLASSES, "ram": RAM_CLASS}
    args = [{"memory": "memory-region", "default": "nullptr"}]
    specs = {
        "acme,ram": dtmap.Spec("acme,ram", RAM_SPEC, classes),
        "acme,sensor": dtmap.Spec(
            "acme,sensor", {**SPECS["acme,sensor"], "args": args}, classes
        ),
    }
    return generate(
        tmp_path,
        config=config,
        sensor=f"memory-region = <&{region}>;",
        specs=specs,
        dts=MEMORY_DTS,
    )


def test_memory_is_the_ram_a_region_is_in(tmp_path):
    gen = memory_generate(tmp_path, "fb")
    assert "SENSOR_DT_DEFINE(dt_sensor, &dt_psram);" in body(gen)


def test_memory_of_a_region_in_no_device_is_absent(tmp_path):
    gen = memory_generate(tmp_path, "ipc")
    assert "SENSOR_DT_DEFINE(dt_sensor, nullptr);" in body(gen)


def test_memory_in_a_ram_without_driver_fails(tmp_path):
    with pytest.raises(DtError, match="has no enabled driver"):
        memory_generate(tmp_path, "fb", config=ALL)


def test_child_path_reads_from_a_grandchild(tmp_path):
    sensor = "sub { timing { hactive = <390>; }; };"
    arg = {"prop": "hactive", "child": "sub/timing"}
    gen = sensor_generate(tmp_path, [arg], sensor)
    assert "SENSOR_DT_DEFINE(dt_sensor, 390);" in body(gen)


OPTIONAL_ARGS = [
    {"reg": 0},
    {"gpio": "reset", "optional": True},
    {"gpio": "enable", "optional": True},
]


def test_absent_optional_is_the_absent_value_of_its_class(tmp_path):
    gen = sensor_generate(tmp_path, OPTIONAL_ARGS, "enable-gpios = <&gpio 5 0>;")
    assert "SENSOR_DT_DEFINE(dt_sensor, 0x30, NO_PIN, PIN(&dt_gpio, 5, 0));" in body(
        gen
    )
    assert "SENSOR_DT_DEFINE(dt_sensor, 0x30, NO_PIN, NO_PIN);" in body(
        sensor_generate(tmp_path, OPTIONAL_ARGS)
    )


OPTIONAL_FIRST = {
    **LIST_SPECS["acme,mem"],
    "args": [{"gpio": "reset", "optional": True}, {"reg": 0}],
}


def test_optional_with_an_absent_value_may_come_first():
    spec("acme,mem", OPTIONAL_FIRST)


def test_optional_without_an_absent_value_must_come_last():
    gpio = {k: v for k, v in CLASSES["gpio"].items() if k != "absent"}
    with pytest.raises(DtError, match="must come last"):
        dtmap.Spec("acme,mem", OPTIONAL_FIRST, {**CLASSES, "gpio": gpio})


ENTRIES_DTS = """/dts-v1/;
/ {
    porta: port-a {
        compatible = "acme,port";

        regulators {
            compatible = "acme,regulators";
        };

        reset-hog {
            gpio-hog;
            gpios = <3 1>;
            output-high;
        };

        detect-hog {
            compatible = "acme,detect";
            gpio-hog;
            gpios = <0 0>;
            input;
        };

        spare-hog {
            gpio-hog;
            gpios = <4 0>;
            output-low;
            status = "disabled";
        };
    };

    portb: port-b {
        compatible = "acme,port";

        strap-hog {
            gpio-hog;
            gpios = <7 0>;
            input;
        };
    };

    portc: port-c {
        compatible = "acme,port";
    };

    expander: expander {
        compatible = "acme,expander";

        enable-hog {
            gpio-hog;
            gpios = <1 0>;
            output-high;
        };
    };
};
"""

ENTRIES_CLASSES = {
    **CLASSES,
    "gpio": {
        **CLASSES["gpio"],
        "entries": [
            {
                "property": "gpio-hog",
                "define": "HOG_DEFINE",
                "args": [
                    {"prop": "gpios", "index": 0},
                    {"prop": "gpios", "index": 1},
                    {"flags": {"input": "IN", "output-high": "HIGH"}},
                ],
            }
        ],
    },
}

ENTRIES_SPECS = {
    "acme,port": {
        "compatible": "acme,port",
        "config": "PORT",
        "class": ["gpio", "intc"],
        "define": "PORT_DEFINE",
        "symbol": {"gpio": "{sym}", "intc": "{sym}_intc"},
        "args": [{"name": True}],
    },
    "acme,expander": {
        "compatible": "acme,expander",
        "config": "EXPANDER",
        "class": "gpio",
        "define": "EXPANDER_DEFINE",
        "symbol": "{sym}_gpio",
        "args": [],
    },
}


def entries_generate(tmp_path, config=("PORT", "EXPANDER"), text=ENTRIES_DTS):
    path, dtb = tmp_path / "e.dts", tmp_path / "e.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    specs = {
        name: dtmap.Spec(name, data, ENTRIES_CLASSES)
        for name, data in ENTRIES_SPECS.items()
    }
    gen = dtmap.Generator(fdt.load(dtb), specs, set(config))
    gen.run()
    return gen


def test_class_entries_follow_each_device(tmp_path):
    gen = entries_generate(tmp_path)
    assert instances(gen, "acme_port").splitlines()[3:] == [
        'PORT_DEFINE(dt_porta, "porta");',
        "HOG_DEFINE(dt_porta, 0, 3, 1, HIGH);",
        "HOG_DEFINE(dt_porta, 1, 0, 0, IN);",
        'PORT_DEFINE(dt_portb, "portb");',
        "HOG_DEFINE(dt_portb, 0, 7, 0, IN);",
        'PORT_DEFINE(dt_portc, "portc");',
    ]


def test_class_entries_take_the_symbol_of_the_class_object(tmp_path):
    gen = entries_generate(tmp_path)
    assert instances(gen, "acme_expander").splitlines()[3:] == [
        "EXPANDER_DEFINE(dt_expander_gpio);",
        "HOG_DEFINE(dt_expander_gpio, 0, 1, 0, HIGH);",
    ]


def test_class_entries_are_read_as_data(tmp_path):
    header = entries_generate(tmp_path).header()
    assert "/port-a/regulators" in header
    assert "/port-a/detect-hog" not in header


def test_no_class_entries_without_the_driver(tmp_path):
    gen = entries_generate(tmp_path, config=("PORT",))
    assert "HOG_DEFINE(dt_expander" not in body(gen)
    assert "HOG_DEFINE(dt_porta, 0, 3, 1, HIGH);" in body(gen)


def test_class_entries_need_their_symbol(tmp_path, monkeypatch):
    entry = {**ENTRIES_CLASSES["gpio"]["entries"][0], "config": "HOG"}
    monkeypatch.setitem(ENTRIES_CLASSES["gpio"], "entries", [entry])
    gen = entries_generate(tmp_path)
    assert "HOG_DEFINE" not in body(gen)
    assert 'PORT_DEFINE(dt_porta, "porta");' in body(gen)
    # Still read as data
    assert "/port-a/detect-hog" not in gen.header()
    gen = entries_generate(tmp_path, config=("PORT", "EXPANDER", "HOG"))
    assert "HOG_DEFINE(dt_porta, 0, 3, 1, HIGH);" in body(gen)
    assert "HOG_DEFINE(dt_expander_gpio, 0, 1, 0, HIGH);" in body(gen)


def test_class_entries_miss_what_an_argument_needs(tmp_path):
    text = ENTRIES_DTS.replace("gpios = <7 0>;", "")
    with pytest.raises(DtError, match="/port-b/strap-hog: missing"):
        entries_generate(tmp_path, text=text)


@pytest.mark.parametrize(
    ("entries", "message"),
    [
        ({"property": "gpio-hog"}, "not a list"),
        ([{"property": "gpio-hog", "define": "HOG_DEFINE"}], "entry"),
        ([{"property": "p", "define": "D", "args": [{"bogus": 1}]}], "argument"),
    ],
)
def test_class_entries_are_checked(entries, message):
    with pytest.raises(DtError, match=message):
        dtmap.load_class("x.class.yaml", {**CLASSES["gpio"], "entries": entries})


def test_absent_of_a_kind_the_class_does_not_provide_fails():
    with pytest.raises(
        DtError, match=r"absent: \['irq'\] neither provided nor the class"
    ):
        dtmap.load_class(
            "x.class.yaml", {**CLASSES["gpio"], "absent": {"irq": "NO_IRQ"}}
        )


def test_absent_of_the_class_itself():
    data = {"class": "pin", "type": "struct pin", "include": "pin.h"}
    dtmap.load_class("x.class.yaml", {**data, "absent": {"pin": "nullptr"}})


@pytest.mark.parametrize(
    ("arg", "expected"),
    [
        ({"supply": "vdd"}, "NO_REG"),
        ({"memory": "memory-region"}, "NO_RAM"),
        ({"self": "codec"}, "NO_CODEC"),
        ({"phandle": "vbus-charger", "as": "charger"}, "NO_CHARGER"),
        ({"dma": "rx", "variadic": True}, None),
    ],
)
def test_absent_value_of_what_an_argument_refers_to(arg, expected):
    absent = {
        "regulator": "NO_REG",
        "ram": "NO_RAM",
        "codec": "NO_CODEC",
        "charger": "NO_CHARGER",
        "dma": "NO_DMA",
    }
    assert dtmap.absent_value(absent, {**arg, "optional": True}) == expected


def test_classes_disagreeing_on_an_absent_value_fail():
    other = {**CLASSES["gpio"], "class": "gpio2", "absent": {"gpio": "NONE"}}
    with pytest.raises(DtError, match="another class has absent 'gpio'"):
        dtmap.absent_values({**CLASSES, "gpio2": other})


def test_first_compatible_with_an_enabled_driver_binds(tmp_path):
    new = {**SPECS["acme,sensor"], "compatible": "acme,new", "config": "NEW"}
    new["define"] = "NEW_DT_DEFINE"
    dts = DTS.replace(
        'compatible = "acme,sensor";', 'compatible = "acme,new", "acme,sensor";'
    )
    specs = {"acme,new": spec("acme,new", new)}
    assert "SENSOR_DT_DEFINE(dt_sensor," in body(
        generate(tmp_path, specs=specs, dts=dts)
    )
    gen = generate(tmp_path, config=(*ALL, "NEW"), specs=specs, dts=dts)
    assert "NEW_DT_DEFINE(dt_sensor," in body(gen)
    assert "SENSOR_DT_DEFINE" not in body(gen)


def test_self_does_not_climb_past_a_disabled_driver(tmp_path):
    other = {
        "compatible": "acme,other",
        "config": "OTHER",
        "class": "sensor",
        "define": "OTHER_DEFINE",
        "provides": {"bus": "&{sym}"},
        "args": [],
    }
    sensor = 'link = <&other>;\n};\nother: other@40 { compatible = "acme,other"; reg = <0x40>;'
    extra = {"acme,other": spec("acme,other", other)}
    args = [{"self": "bus", "of": "link"}]
    with pytest.raises(DtError, match="other@40, which has no enabled driver"):
        sensor_generate(tmp_path, args, sensor, extra=extra)
    gen = sensor_generate(tmp_path, args, sensor, extra=extra, config=(*ALL, "OTHER"))
    assert "SENSOR_DT_DEFINE(dt_sensor, &dt_other);" in body(gen)


def test_self_of_passes_the_specifier(tmp_path):
    other = {
        "compatible": "acme,other",
        "config": "OTHER",
        "class": "sensor",
        "define": "OTHER_DEFINE",
        "provides": {"bus": "PORT(&{sym}, {0})"},
        "args": [],
    }
    sensor = (
        "link = <&other 1>;\n};\n"
        'other: other@40 { compatible = "acme,other"; reg = <0x40>; #link-cells = <1>;'
    )
    extra = {"acme,other": spec("acme,other", other)}
    args = [{"self": "bus", "of": "link"}]
    config = (*ALL, "OTHER")
    gen = sensor_generate(tmp_path, args, sensor, extra=extra, config=config)
    assert "SENSOR_DT_DEFINE(dt_sensor, PORT(&dt_other, 1));" in body(gen)
    with pytest.raises(DtError, match="'link': .*/other@40 takes 1 cells"):
        sensor_generate(
            tmp_path,
            args,
            sensor.replace("<&other 1>", "<&other>"),
            extra=extra,
            config=config,
        )


def test_disabled_partitions_are_left_out(tmp_path):
    text = PARTITIONS_DTS.replace(
        'label = "firmware-slot-1";', 'label = "firmware-slot-1"; status = "disabled";'
    )
    header = dtmap.partitions_header(compile_tree(tmp_path, text))
    assert "PART_SAFE_FIRMWARE_OFFSET" in header
    assert "FIRMWARE_SLOT_1" not in header


def test_overlapping_partitions_fail(tmp_path):
    text = PARTITIONS_DTS.replace("reg = <0xff000 0x180>", "reg = <0x7f000 0x2000>")
    with pytest.raises(DtError, match="mfg-info@ff000: overlaps .*partition@0"):
        dtmap.partitions_header(compile_tree(tmp_path, text))


def test_partition_without_reg_fails(tmp_path):
    text = PARTITIONS_DTS.replace("reg = <0xff000 0x180>;", "")
    with pytest.raises(DtError, match="mfg-info@ff000: no 'reg'"):
        dtmap.partitions_header(compile_tree(tmp_path, text))


@pytest.mark.parametrize(
    "old, new, message",
    [
        ("reg = <0x2000 0x100>;", "", "/bus@2000: no 'reg'"),
        ("#clock-cells = <1>;", "", "/ctrl@1000: no '#clock-cells'"),
        ('function = "scl";\n                input-enable;', "", "no 'function'"),
        ("clocks = <&ctrl 3>;", "clocks = <&ctrl>;", "/ctrl@1000 takes 1 cells"),
    ],
    ids=["reg", "cells", "function", "specifier"],
)
def test_missing_data_fails_with_the_node(tmp_path, old, new, message):
    assert old in DTS
    with pytest.raises(DtError, match=message):
        generate(tmp_path, dts=DTS.replace(old, new))


def test_dma_without_names_fails(tmp_path):
    data = {**SPECS["acme,bus"], "args": [{"dma": "rx"}]}
    specs = {"acme,bus": spec("acme,bus", data)}
    with pytest.raises(DtError, match="/bus@2000: no 'dma-names'"):
        generate(tmp_path, specs=specs, bus="dmas = <&ctrl 1>;")


def test_dma_missing_from_names_is_absent(tmp_path):
    bus = 'dmas = <&ctrl 1>;\n            dma-names = "tx";'
    data = {**SPECS["acme,bus"], "args": [{"dma": "rx", "default": "nullptr"}]}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, bus=bus)
    assert re.search(r"BUS_DT_DEFINE\(dt_bus, nullptr\);", body(gen))
    data = {**SPECS["acme,bus"], "args": [{"dma": "rx"}]}
    with pytest.raises(DtError, match="/bus@2000: missing what"):
        generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, bus=bus)


def test_boolean_defaults_and_values_are_c(tmp_path):
    args = [
        {"prop": "absent", "default": False},
        {"prop": "missing", "default": True},
        {"string": "mode", "values": {"fast": True}},
    ]
    gen = sensor_generate(tmp_path, args, 'mode = "fast";')
    assert "SENSOR_DT_DEFINE(dt_sensor, false, true, true);" in body(gen)


MODELS = {"acme,s1": "&s1_part", "acme,s2": "&s2_part"}


@pytest.mark.parametrize(
    "compatible, expected",
    [('"acme,s2", "acme,sensor"', "&s2_part"), ('"acme,sensor"', "&any_part")],
)
def test_compatible_names_the_model(tmp_path, compatible, expected):
    dts = GPIO_DTS.replace('compatible = "acme,sensor";', f"compatible = {compatible};")
    args = [{"compatible": True, "values": MODELS, "default": "&any_part"}]
    gen = sensor_generate(tmp_path, args, dts=dts)
    assert f"SENSOR_DT_DEFINE(dt_sensor, {expected});" in body(gen)


def test_compatible_model_is_required_without_default(tmp_path):
    args = [{"compatible": True, "values": MODELS}]
    with pytest.raises(DtError, match="missing what"):
        sensor_generate(tmp_path, args)


def test_compatible_needs_values():
    data = {**SPECS["acme,sensor"], "args": [{"compatible": True}]}
    with pytest.raises(DtError, match="'compatible' needs 'values'"):
        spec("acme,sensor", data)


def test_compatible_models_get_kconfig_symbols():
    data = {**SPECS["acme,sensor"], "args": [{"compatible": True, "values": MODELS}]}
    specs = {"acme,sensor": [spec("acme,sensor", data)]}
    assert dtmap.kconfig_compatibles(specs) == sorted(
        ["acme,s1", "acme,s2", "acme,sensor", dtmap.PARTITIONS]
    )


def test_null_default_is_rejected():
    data = {**SPECS["acme,sensor"], "args": [{"prop": "x", "default": None}]}
    with pytest.raises(DtError, match="'default' has no value"):
        spec("acme,sensor", data)


def write_specs(root, specs):
    (root / "drivers").mkdir(parents=True)
    for name in ("clk", "bus"):
        (root / "drivers" / f"{name}.class.yaml").write_text(
            f"class: {name}\ntype: t\ninclude: {name}.h\n"
        )
    for name, text in specs.items():
        (root / "drivers" / f"{name}.dtmap.yaml").write_text(text)


def test_instance_files_of_specs_sharing_one_of_their_compatibles(tmp_path):
    write_specs(
        tmp_path,
        {
            "a": "compatible:\n  - acme,one\n  - acme,two\n"
            "config: A\nclass: clk\ndefine: A\n",
            "b": "compatible: acme,two\nconfig: B\nclass: bus\ndefine: B\n",
        },
    )
    assert dtmap.instance_files(dtmap.load_specs(tmp_path)) == [
        "pbl/devicetree/instances/acme_one_clk.inc",
        "pbl/devicetree/instances/acme_two_bus.inc",
    ]


def test_instance_files_of_drivers_told_apart_by_what_the_node_drives(tmp_path):
    write_specs(
        tmp_path,
        {
            "a": "compatible: acme,one\nconfig: A\nclass: clk\ndefine: A\n",
            "b": "compatible: acme,one\nconfig: B\nclass: clk\ndefine: B\n"
            "drives: acme,panel\n",
            "c": "compatible: acme,one\nconfig: C\nclass: bus\ndefine: C\n"
            "drives: acme,ram\n",
        },
    )
    assert dtmap.instance_files(dtmap.load_specs(tmp_path)) == [
        "pbl/devicetree/instances/acme_one_bus.inc",
        "pbl/devicetree/instances/acme_one_clk.inc",
        "pbl/devicetree/instances/acme_one_clk_acme_panel.inc",
    ]


def test_instance_file_of_a_spec_for_several_compatibles(tmp_path):
    write_specs(
        tmp_path,
        {
            "panel": "compatible:\n  - acme,one\n  - acme,two\nconfig: A\nclass: clk\ndefine: A\n",
        },
    )
    assert dtmap.instance_files(dtmap.load_specs(tmp_path)) == [
        "pbl/devicetree/instances/panel.inc",
    ]


def test_specs_sharing_a_compatible_need_a_class(tmp_path):
    write_specs(
        tmp_path,
        {
            "a": "compatible: acme,two\nconfig: A\nclass: clk\n",
            "b": "compatible: acme,two\nconfig: B\n",
        },
    )
    with pytest.raises(DtError, match="b.dtmap.yaml: sharing 'acme,two' needs a class"):
        dtmap.load_specs(tmp_path)


def test_specs_need_their_own_instance_file(tmp_path):
    write_specs(
        tmp_path,
        {
            "a": "compatible: acme,a-b\nconfig: A\nclass: clk\ndefine: A\n",
            "b": "compatible: acme,a_b\nconfig: B\nclass: bus\ndefine: B\n",
        },
    )
    with pytest.raises(DtError, match="same instance file"):
        dtmap.load_specs(tmp_path)


def test_depfile_paths_may_have_spaces():
    text = "board.dtb: /a\\ b/x.dts \\\n  /a\\ b/y.dtsi /c/z.h\n"
    assert dtmap.depfile_sources(text) == ["/a b/x.dts", "/a b/y.dtsi", "/c/z.h"]


def test_main_only_writes_what_changed_and_drops_stale_files(tmp_path, monkeypatch):
    write_specs(
        tmp_path, {"a": "compatible: acme,a\nconfig: A\nclass: clk\ndefine: A\n"}
    )
    (tmp_path / ".config").write_text("")
    out = tmp_path / "out"
    stale = out / "pbl" / "devicetree" / "instances" / "gone.inc"
    stale.parent.mkdir(parents=True)
    stale.write_text("")
    argv = ["dtmap.py", "--srcdir", str(tmp_path), "--outdir", str(out)]
    monkeypatch.setattr(sys, "argv", [*argv, "--config", str(tmp_path / ".config")])
    dtmap.main()
    assert not stale.exists()
    files = [out / "pbl" / "devicetree" / "devices.h", stale.with_name("acme_a.inc")]
    for path in files:
        os.utime(path, (1, 1))
    dtmap.main()
    assert [path.stat().st_mtime for path in files] == [1, 1]


def test_header_values_in_any_integer_form(tmp_path):
    header = tmp_path / "h.h"
    header.write_text(
        "#define P_A 1\n#define P_B 0x10\n#define P_C 3 /* c */\n#define P_D (4)\n"
        "#define P_E 5U\n#define P_F (0x6UL) // f\n#define P_G (1 << 2)\n"
    )
    values = {"A": 1, "B": 16, "C": 3, "D": 4, "E": 5, "F": 6}
    assert dtmap.header_defines(header, "P_") == values


def test_nodes_with_the_same_symbol_fail(tmp_path):
    dts = DTS.replace("sensor: sensor@30", "a-b@30").replace(
        "            %(sensor)s\n        };",
        '            %(sensor)s\n        };\n        a_b@30 { compatible = "acme,sensor";'
        ' reg = <0x30>; mount-matrix = "1", "0"; };',
    )
    with pytest.raises(DtError, match="a_b@30: 'dt_node_bus_2000_a_b_30' is also"):
        generate(tmp_path, dts=dts)


def depends(gen):
    return [
        line for line in gen.deps_source().splitlines() if "PBL_DEVICE_DEPS" in line
    ]


def test_devices_a_node_refers_to_come_first(tmp_path):
    gen = generate(tmp_path)
    # The sensor only refers to its bus, which is its parent
    assert depends(gen) == [
        "PBL_DEVICE_DEPS_DEFINE(dt_bus, &acme_intc.dev, &acme_clk.dev);"
    ]
    assert instances(gen, "acme_bus").endswith(
        "&dt_bus_default);\nPBL_DEVICE_DEPENDS_LIST(dt_bus, &dt_bus.dev);\n"
    )


def test_a_needed_device_is_listed_once(tmp_path):
    args = [{"gpio": "reset"}, {"gpio": "enable"}, {"clock": 0}, {"parent": "bus"}]
    sensor = (
        "reset-gpios = <&gpio 1 0>; enable-gpios = <&gpio 2 0>; clocks = <&ctrl 1>;"
    )
    gen = sensor_generate(tmp_path, args, sensor)
    deps = depends(gen)
    assert "PBL_DEVICE_DEPS_DEFINE(dt_sensor, &dt_gpio.dev, &acme_clk.dev);" in deps
    assert set(re.findall(r"#include <(.+)>", instances(gen, "acme_sensor"))) == {
        "bus.h",
        "clk.h",
        "gpio.h",
        "pbl/devicetree/devices.h",
    }


def test_redirected_and_listed_references_are_needed(tmp_path):
    args = [{"gpio": "reset", "child": "sub"}, {"self": "bus", "of": "link"}]
    sensor = "link = <&pinctrl>; sub { reset-gpios = <&gpio 9 0>; };"
    data = {**SPECS["acme,pinctrl"], "class": "bus", "define": "CTL_DEFINE", "args": []}
    del data["pinctrl"]
    extra = {"acme,pinctrl": spec("acme,pinctrl", data)}
    dts = GPIO_DTS.replace("pinctrl-0 = <&bus_default>;", "").replace(
        'pinctrl-names = "default";', ""
    )
    gen = sensor_generate(tmp_path, args, sensor, dts=dts, extra=extra)
    assert (
        "PBL_DEVICE_DEPS_DEFINE(dt_sensor, &dt_gpio.dev, &dt_pinctrl.dev);"
        in depends(gen)
    )


def test_every_class_object_of_an_instance_gets_what_it_needs(tmp_path):
    data = {
        **SPECS["acme,bus"],
        "class": ["bus", "sensor"],
        "symbol": {"bus": "{sym}", "sensor": "{sym}_sensor"},
        "args": [{"clock": 0}],
    }
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})
    assert depends(gen) == [
        "PBL_DEVICE_DEPS_DEFINE(dt_bus, &acme_clk.dev);",
        "PBL_DEVICE_DEPS_DEFINE(dt_bus_sensor, &acme_clk.dev);",
    ]


def test_instances_with_their_own_symbol_get_what_they_need(tmp_path):
    data = {**SPECS["acme,bus"], "symbol": "acme_bus0", "args": [{"clock": 0}]}
    gen = generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)})
    assert depends(gen) == ["PBL_DEVICE_DEPS_DEFINE(acme_bus0, &acme_clk.dev);"]


def test_classes_say_where_their_device_is(tmp_path):
    classes = {
        **CLASSES,
        "bus": {**CLASSES["bus"], "device": "&{sym}"},
        "clk": {**CLASSES["clk"], "device": False},
        "gpio": {**CLASSES["gpio"], "device": "&{sym}.port.dev"},
    }
    args = [{"clock": 0}, {"gpio": "reset"}]
    specs = {
        "acme,ctrl": dtmap.Spec("ctrl", SPECS["acme,ctrl"], classes),
        "acme,gpio": dtmap.Spec("gpio", GPIO_SPEC, classes),
        "acme,bus": dtmap.Spec("bus", {**SPECS["acme,bus"], "args": args}, classes),
    }
    bus = "reset-gpios = <&gpio 1 0>;"
    gen = generate(tmp_path, config=(*ALL, "GPIO"), bus=bus, specs=specs, dts=GPIO_DTS)
    assert depends(gen) == ["PBL_DEVICE_DEPS_DEFINE(dt_bus, &dt_gpio.port.dev);"]
    assert "PBL_DEVICE_DEPENDS_LIST(dt_bus, &dt_bus);" in instances(gen, "acme_bus")


def test_only_dependency_lists_include_driver_headers(tmp_path):
    classes = {**CLASSES, "clk": {**CLASSES["clk"], "driver-include": "clk/driver.h"}}
    specs = {"acme,ctrl": dtmap.Spec("ctrl", SPECS["acme,ctrl"], classes)}
    gen = generate(tmp_path, specs=specs)
    assert set(re.findall(r"#include <(.+)>", gen.deps_source())) == {
        "clk/driver.h",
        "intc.h",
        "pbl/devicetree/devices.h",
        "pbl/device.h",
    }
    assert "clk/driver.h" not in instances(gen, "acme_bus")


def test_functions_and_children_of_a_device_do_not_need_it(tmp_path):
    classes = {**CLASSES, **PMIC_CLASSES}
    classes["regulator"] = {
        **PMIC_CLASSES["regulator"],
        "provides": {"regulator": "&{sym}"},
    }
    group = [dtmap.Spec(f"p{i}", s, classes) for i, s in enumerate(PMIC_SPECS)]
    for s in group:
        s.file = f"acme_pmic_{s.classes[0]}"
    args = [{"supply": "vdd"}, {"gpio": "reset"}]
    specs = {
        "acme,pmic": group,
        "acme,sensor": spec("acme,sensor", {**SPECS["acme,sensor"], "args": args}),
    }
    # The PMIC is its own supply: a device inside it is no dependency of it either
    dts = PMIC_DTS.replace(
        "monitored-battery", "vin-supply = <&ldo1>; monitored-battery"
    ).replace(
        'mount-matrix = "-1", "0";',
        'mount-matrix = "-1", "0"; vdd-supply = <&buck1>; reset-gpios = <&pmic 3 0>;',
    )
    group[0].args.append({"supply": "vin"})
    config = (*ALL, "PMIC", "GPIO", "CHARGER", "REGULATOR")
    gen = generate(tmp_path, config=config, specs=specs, dts=dts)
    assert "PMIC_DEFINE(dt_pmic, &dt_bus, 0x6b, &dt_ldo1);" in body(gen)
    assert [line for line in depends(gen) if "dt_bus," not in line] == [
        "PBL_DEVICE_DEPS_DEFINE(dt_sensor, &dt_buck1.dev, &dt_pmic_gpio.dev);"
    ]


@pytest.mark.parametrize("hog", [False, True])
def test_pin_controller_with_a_hog_comes_up_first(tmp_path, hog):
    classes = {
        **CLASSES,
        "pinctrl_controller": {
            "class": "pinctrl_controller",
            "type": "struct pin_controller",
            "include": "pinctrl.h",
            "device": "&{sym}.dev",
        },
    }
    data = {
        "compatible": "acme,pinctrl",
        "config": "BUS",
        "class": "pinctrl_controller",
        "define": "PINCTRL_DEFINE",
        "args": [{"pinctrl": "default", "default": "nullptr"}],
    }
    group = [
        dtmap.Spec("pins", SPECS["acme,pinctrl"], classes),
        dtmap.Spec("controller", data, classes),
    ]
    for s in group:
        s.file = f"acme_pinctrl_{s.classes[0]}"
    gpio = {**GPIO_SPEC, "define": "GPIO_DEFINE", "args": []}
    dts = GPIO_DTS.replace(
        "#gpio-cells = <2>;", "#gpio-cells = <2>; gpio-ranges = <&pinctrl 0 0 32>;"
    )
    if hog:
        dts = dts.replace(
            'compatible = "acme,pinctrl";',
            'compatible = "acme,pinctrl"; pinctrl-0 = <&bus_default>;'
            ' pinctrl-names = "default";',
        )
    specs = {"acme,pinctrl": group, "acme,gpio": spec("acme,gpio", gpio)}
    gen = generate(tmp_path, config=(*ALL, "GPIO"), specs=specs, dts=dts)
    needs = {
        re.search(r"DEFINE\((\w+)", line).group(1)
        for line in depends(gen)
        if "&dt_pinctrl.dev" in line
    }
    assert needs == ({"dt_bus", "dt_gpio"} if hog else set())


def test_absent_optional_providers_are_not_needed(tmp_path):
    args = [{"reg": 0}, {"gpio": "reset", "optional": True}]
    assert "dt_sensor" not in "".join(depends(sensor_generate(tmp_path, args)))


def test_disabled_needed_device_fails(tmp_path):
    dts = GPIO_DTS.replace(
        "#gpio-cells = <2>;", '#gpio-cells = <2>; status = "disabled";'
    )
    with pytest.raises(DtError, match="'gpio' from /gpio@900, which is disabled"):
        sensor_generate(
            tmp_path, [{"gpio": "reset"}], "reset-gpios = <&gpio 1 0>;", dts=dts
        )


def test_devices_needing_each_other_fail(tmp_path):
    gate = {
        "compatible": "acme,gate",
        "config": "GATE",
        "class": "clk",
        "define": "GATE_DEFINE",
        "args": [{"gpio": "enable"}],
    }
    specs = {
        "acme,gate": spec("acme,gate", gate),
        "acme,gpio": spec("acme,gpio", {**GPIO_SPEC, "args": [{"clock": 0}]}),
    }
    dts = GPIO_DTS.replace(
        "#gpio-cells = <2>;",
        "#gpio-cells = <2>;\n        clocks = <&gate 0>;\n    };\n"
        '    gate: gate@800 {\n        compatible = "acme,gate";\n        reg = <0x800 0x100>;\n'
        "        #clock-cells = <1>;\n        enable-gpios = <&gpio 1 0>;",
    )
    with pytest.raises(
        DtError, match=r"need each other: &dt_gpio.dev -> &dt_gate.dev -> &dt_gpio.dev"
    ):
        generate(tmp_path, config=(*ALL, "GPIO", "GATE"), specs=specs, dts=dts)


def test_specs_do_not_share_their_arguments():
    data = {**SPECS["acme,sensor"], "args": [{"reg": 0}]}
    spec("acme,sensor", data).args.append({"prop": "x"})
    assert data["args"] == [{"reg": 0}]


def test_children_of_a_disabled_container_are_left_out(tmp_path):
    dts = PMIC_DTS.replace(
        "            regulators {",
        '            regulators {\n                status = "disabled";',
    )
    gen = pmic_generate(tmp_path, dts=dts)
    assert "REG_DEFINE" not in instances(gen, "acme_pmic_regulator")


def test_label_clashing_with_a_class_object_fails(tmp_path):
    dts = DTS.replace("    bus: bus@2000 {", GPIO_NODE + "    bus: bus@2000 {")
    dts = dts.replace("sensor: sensor@30", "gpio3_intc: sensor@30")
    specs = {**{k: spec(k) for k in SPECS}, "acme,gpio": spec("acme,gpio", GPIO_PORT)}
    with pytest.raises(DtError, match="'dt_gpio3_intc' is also"):
        generate(tmp_path, specs=specs, dts=dts)


def test_unlabelled_providers_are_needed(tmp_path):
    reg_class = {
        "class": "regulator",
        "type": "struct regulator",
        "include": "regulator.h",
    }
    classes = {**CLASSES, "regulator": reg_class}
    ldo = dtmap.Spec(
        "ldo",
        {
            "compatible": "acme,ldo",
            "config": "LDO",
            "class": "regulator",
            "define": "LDO_DEFINE",
            "provides": {"regulator": "LDO_ID"},
            "args": [],
        },
        classes,
    )
    args = [{"supply": "vdd"}]
    dts = GPIO_DTS.replace(
        "    ctrl: ctrl@1000 {",
        '    ldo@800 {\n        compatible = "acme,ldo";\n        reg = <0x800 0x10>;\n'
        "        phandle = <0x99>;\n    };\n    ctrl: ctrl@1000 {",
    )
    gen = sensor_generate(
        tmp_path,
        args,
        "vdd-supply = <0x99>;",
        dts=dts,
        extra={"acme,ldo": [ldo]},
        config=(*ALL, "LDO"),
    )
    assert "SENSOR_DT_DEFINE(dt_sensor, LDO_ID);" in body(gen)
    assert "PBL_DEVICE_DEPS_DEFINE(dt_sensor, &dt_node_ldo_800.dev);" in depends(gen)
    assert "extern const struct regulator dt_node_ldo_800;" in gen.header()


def test_specs_of_the_application(tmp_path):
    write_specs(tmp_path / "os", {})
    app = tmp_path / "app" / "drivers"
    app.mkdir(parents=True)
    (app / "thing.dtmap.yaml").write_text(
        "compatible: acme,thing\nconfig: THING\nclass: bus\ndefine: THING_DEFINE\nargs: []\n"
    )
    assert "acme,thing" not in dtmap.load_specs(tmp_path / "os")
    assert "acme,thing" in dtmap.load_specs(tmp_path / "os", tmp_path / "app")


BOARD_TREES = sorted(
    path.relative_to(REPO).as_posix() for path in (REPO / "boards").glob("*/*.dts")
)


@pytest.mark.parametrize("dts", BOARD_TREES)
def test_board_trees_generate_with_every_driver(tmp_path, dts):
    dtc()
    if shutil.which("cc") is None:
        pytest.skip("needs cc")
    specs = dtmap.load_specs(REPO)
    dtb, _ = dtmap.compile_dts(
        REPO / dts, "cc", [REPO / "boards", REPO / "dts", REPO / "include"], tmp_path
    )
    tree = fdt.load(dtb)
    config = {s.config for group in specs.values() for s in group}
    board = Path(dts).parent.name
    qualifier = Path(dts).stem[len(board) + 1 :] or None
    roles = dtmap.merge_roles(dtmap.role_files(REPO, board, None, variant=qualifier))
    role_classes = dtmap.load_roles(dtmap.load_classes(REPO))
    gen = dtmap.Generator(tree, specs, config, role_classes, roles)
    gen.run()
    assert "_DEFINE(" in "".join(gen.instances().values())
    assert "extern const" in gen.header()
    if "flash" in roles:
        dtmap.partitions_header(tree, roles["flash"])


def test_every_board_has_its_tree():
    assert len(BOARD_TREES) >= 9


def assigned_generate(tmp_path, bus):
    data = {
        **SPECS["acme,bus"],
        "args": [{"name": True}, {"assigned-clocks": "ASSIGNED", "optional": True}],
    }
    return generate(tmp_path, bus=bus, specs={"acme,bus": spec("acme,bus", data)})


def test_assigned_clocks_become_items(tmp_path):
    gen = assigned_generate(
        tmp_path,
        "assigned-clocks = <&ctrl 3>, <&ctrl 4>, <&ctrl 5>;\n"
        "        assigned-clock-parents = <&ctrl 1>, <0>, <&ctrl 2>;\n"
        "        assigned-clock-rates = <0>, <1000>;",
    )
    assert (
        'BUS_DT_DEFINE(dt_bus, "bus", ASSIGNED(CLK(&acme_clk, 3), CLK(&acme_clk, 1), 0), '
        "ASSIGNED(CLK(&acme_clk, 4), {}, 1000), ASSIGNED(CLK(&acme_clk, 5), CLK(&acme_clk, 2), 0));"
        in body(gen)
    )


def test_no_assigned_clocks_end_the_arguments(tmp_path):
    gen = assigned_generate(tmp_path, "")
    assert 'BUS_DT_DEFINE(dt_bus, "bus");' in body(gen)


@pytest.mark.parametrize(
    "bus, message",
    [
        ("assigned-clocks = <&ctrl 3>;", "has no parent nor rate"),
        (
            "assigned-clocks = <&ctrl 3>;\n        assigned-clock-parents = <0>;",
            "has no parent nor rate",
        ),
        (
            "assigned-clocks = <&ctrl 3>;\n        assigned-clock-rates = <1>, <2>;",
            "more assigned parents or rates",
        ),
    ],
    ids=["nothing", "empty-parent", "too-many-rates"],
)
def test_assigned_clocks_need_a_parent_or_rate(tmp_path, bus, message):
    with pytest.raises(DtError, match=message):
        assigned_generate(tmp_path, bus)


def test_named_clock_a_node_may_lack(tmp_path):
    data = {
        **SPECS["acme,bus"],
        "args": [{"clock": "core"}, {"clock": "ref", "default": "NO_CLK"}],
    }
    specs = {"acme,bus": spec("acme,bus", data)}
    bus = 'clock-names = "core";'
    assert "BUS_DT_DEFINE(dt_bus, CLK(&acme_clk, 3), NO_CLK);" in body(
        generate(tmp_path, bus=bus, specs=specs)
    )
    data["args"][1] = {"clock": "ref"}
    with pytest.raises(DtError, match="no 'ref' in 'clock-names'"):
        generate(tmp_path, bus=bus, specs={"acme,bus": spec("acme,bus", data)})


def test_optional_clock_of_a_reserved_provider(tmp_path):
    dts = DTS.replace(
        "interrupt-controller;\n",
        'interrupt-controller;\n        status = "reserved";\n',
        1,
    )
    data = {
        **SPECS["acme,bus"],
        "args": [{"name": True}, {"clock": 0, "optional": True}],
    }
    specs = {"acme,bus": spec("acme,bus", data)}
    assert 'BUS_DT_DEFINE(dt_bus, "bus");' in body(
        generate(tmp_path, specs=specs, dts=dts)
    )
    data["args"][1] = {"clock": 0}
    with pytest.raises(DtError, match="which is disabled"):
        generate(tmp_path, specs={"acme,bus": spec("acme,bus", data)}, dts=dts)


def test_power_domains_and_required_opps(tmp_path):
    classes = {
        **CLASSES,
        "pd": {
            "class": "pd",
            "type": "struct pd",
            "include": "pd.h",
            "provides": {"power-domain": "PD(&{sym}, {0})"},
        },
    }
    dts = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    opp-table {
        compatible = "operating-points-v2";
        fast: opp-4 { opp-level = <4>; };
    };
    pmu: pmu@1000 {
        compatible = "acme,pmu";
        reg = <0x1000 0x100>;
        #power-domain-cells = <1>;
    };
    rcc: rcc@2000 {
        compatible = "acme,rcc";
        reg = <0x2000 0x100>;
        power-domains = <&pmu 0>;
        required-opps = <&fast>;
    };
};
"""
    specs = {
        "acme,pmu": {
            "compatible": "acme,pmu",
            "config": "PMU",
            "class": "pd",
            "define": "PMU",
        },
        "acme,rcc": {
            "compatible": "acme,rcc",
            "config": "RCC",
            "class": "pd",
            "define": "RCC",
            "args": [{"power-domain": 0}, {"prop": "opp-level", "of": "required-opps"}],
        },
    }
    path, dtb = tmp_path / "pd.dts", tmp_path / "pd.dtb"
    path.write_text(dts)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {name: dtmap.Spec(name, data, classes) for name, data in specs.items()}
    gen = dtmap.Generator(fdt.load(dtb), loaded, {"PMU", "RCC"})
    gen.run()
    assert "RCC(dt_rcc, PD(&dt_pmu, 0), 4);" in body(gen)
    assert "PBL_DEVICE_DEPS_DEFINE(dt_rcc, &dt_pmu.dev);" in depends(gen)


def test_entry_of_a_phandle_list(tmp_path):
    classes = {
        **CLASSES,
        "dma": {"class": "dma", "type": "struct dma", "include": "dma.h"},
    }
    dts = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    dma1: dma@1000 {
        compatible = "acme,dma";
        reg = <0x1000 0x100>;
    };
    dma2: dma@2000 {
        compatible = "acme,dma";
        reg = <0x2000 0x100>;
    };
    mux: mux@3000 {
        compatible = "acme,mux";
        reg = <0x3000 0x100>;
        dma-masters = <&dma1>, <&dma2>;
    };
};
"""
    specs = {
        "acme,mux": {
            "compatible": "acme,mux",
            "config": "MUX",
            "class": "dma",
            "define": "MUX",
            "args": [
                {"reg": 0},
                {"reg": 0, "of": "dma-masters"},
                {"reg": 0, "of": "dma-masters", "entry": 1},
            ],
        },
    }
    path, dtb = tmp_path / "mux.dts", tmp_path / "mux.dtb"
    path.write_text(dts)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {name: dtmap.Spec(name, data, classes) for name, data in specs.items()}
    gen = dtmap.Generator(fdt.load(dtb), loaded, {"MUX"})
    gen.run()
    assert "MUX(dt_mux, 0x3000, 0x1000, 0x2000);" in body(gen)

    specs["acme,mux"]["args"][2]["entry"] = 2
    loaded = {name: dtmap.Spec(name, data, classes) for name, data in specs.items()}
    with pytest.raises(DtError, match="'dma-masters' has no entry 2"):
        dtmap.Generator(fdt.load(dtb), loaded, {"MUX"}).run()


def test_entry_steps_over_the_cells_of_each_target(tmp_path):
    classes = {
        **CLASSES,
        "dma": {"class": "dma", "type": "struct dma", "include": "dma.h"},
    }
    dts = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    dma1: dma@1000 {
        compatible = "acme,dma";
        reg = <0x1000 0x100>;
        #dma-masters-cells = <1>;
    };
    dma2: dma@2000 {
        compatible = "acme,dma";
        reg = <0x2000 0x100>;
        #dma-masters-cells = <1>;
    };
    mux: mux@3000 {
        compatible = "acme,mux";
        reg = <0x3000 0x100>;
        dma-masters = <&dma1 1>, <&dma2 0>;
    };
};
"""
    specs = {
        "acme,mux": {
            "compatible": "acme,mux",
            "config": "MUX",
            "class": "dma",
            "define": "MUX",
            "args": [
                {"reg": 0},
                {"reg": 0, "of": "dma-masters", "entry": 1},
            ],
        },
    }
    path, dtb = tmp_path / "mux.dts", tmp_path / "mux.dtb"
    path.write_text(dts)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {name: dtmap.Spec(name, data, classes) for name, data in specs.items()}
    gen = dtmap.Generator(fdt.load(dtb), loaded, {"MUX"})
    gen.run()
    assert "MUX(dt_mux, 0x3000, 0x2000);" in body(gen)

    specs["acme,mux"]["args"][1]["entry"] = 2
    loaded = {name: dtmap.Spec(name, data, classes) for name, data in specs.items()}
    with pytest.raises(DtError, match="'dma-masters' has no entry 2"):
        dtmap.Generator(fdt.load(dtb), loaded, {"MUX"}).run()


def test_router_driver_bound_by_its_masters(tmp_path):
    classes = {
        **CLASSES,
        "dma": {"class": "dma", "type": "struct dma", "include": "dma.h"},
    }
    dts = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    dma1: dma@1000 {
        compatible = "acme,dma";
        reg = <0x1000 0x100>;
    };
    bdma: dma@2000 {
        compatible = "acme,bdma";
        reg = <0x2000 0x100>;
    };
    mux1: mux@3000 {
        compatible = "acme,mux";
        reg = <0x3000 0x100>;
        dma-masters = <&dma1>;
    };
    mux2: mux@4000 {
        compatible = "acme,mux";
        reg = <0x4000 0x100>;
        dma-masters = <&bdma>;
    };
};
"""
    group = [
        {
            "compatible": "acme,mux",
            "config": "MUX",
            "class": "dma",
            "define": define,
            "masters": master,
            "args": [{"reg": 0}],
        }
        for define, master in (("MUX", "acme,dma"), ("BMUX", "acme,bdma"))
    ]
    path, dtb = tmp_path / "mux.dts", tmp_path / "mux.dtb"
    path.write_text(dts)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = [dtmap.Spec(f"m{i}", data, classes) for i, data in enumerate(group)]
    loaded[0].file = "acme_mux_dma_acme_dma"
    loaded[1].file = "acme_mux_dma_acme_bdma"
    gen = dtmap.Generator(fdt.load(dtb), {"acme,mux": loaded}, {"MUX"})
    gen.run()
    assert "MUX(dt_mux1, 0x3000);" in instances(gen, "acme_mux_dma_acme_dma")
    assert "BMUX(dt_mux2, 0x4000);" in instances(gen, "acme_mux_dma_acme_bdma")
    assert "\nMUX(dt_mux2" not in "\n" + body(gen)
    assert "acme,bdma" in dtmap.kconfig_compatibles({"acme,mux": loaded})


def test_from_the_node_pointing_here(tmp_path):
    classes = {
        **CLASSES,
        "ram": {
            "class": "ram",
            "type": "struct ram",
            "include": "ram.h",
            "provides": {"ram": "&{sym}"},
        },
        "disp": {"class": "disp", "type": "struct disp", "include": "disp.h"},
    }
    dts = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    reserved-memory {
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;
        fb_mem: framebuffer@70000000 {
            reg = <0x70000000 0x1000>;
        };
    };
    framebuffer {
        compatible = "simple-framebuffer";
        memory-region = <&fb_mem>;
        width = <32>;
        display = <&lcd>;
    };
    fmc: memc@1000 {
        compatible = "acme,memc";
        reg = <0x1000 0x100>;
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;
        sdram@70000000 {
            reg = <0x70000000 0x100000>;
        };
    };
    lcd: lcd@2000 {
        compatible = "acme,lcd";
        reg = <0x2000 0x100>;
    };
};
"""
    specs = {
        "acme,memc": {
            "compatible": "acme,memc",
            "config": "MEMC",
            "class": "ram",
            "define": "MEMC",
        },
        "acme,lcd": {
            "compatible": "acme,lcd",
            "config": "LCD",
            "class": "disp",
            "define": "LCD",
            "args": [
                {"prop": "width", "from": "display"},
                {"reg": 0, "from": "display", "of": "memory-region"},
                {"memory": "memory-region", "from": "display"},
                {"prop": "height", "from": "display", "default": 0},
            ],
        },
    }
    path, dtb = tmp_path / "fb.dts", tmp_path / "fb.dtb"
    path.write_text(dts)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {name: dtmap.Spec(name, data, classes) for name, data in specs.items()}
    gen = dtmap.Generator(fdt.load(dtb), loaded, {"MEMC", "LCD"})
    gen.run()
    assert "LCD(dt_lcd, 32, 0x70000000, &dt_fmc, 0);" in body(gen)


REGS_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    soc {
        compatible = "simple-bus";
        #address-cells = <1>;
        #size-cells = <1>;
        ranges = <0x0 0x40000000 0x100000>;

        rcc: clock-controller@1000 {
            reg = <0x1000 0x400>;
            acme,num-gates = <12>;
            #clock-cells = <1>;
        };

        timer@3000 {
            compatible = "acme,lptimer";
            reg = <0x3000 0x400>;
            interrupts = <7>;
            clocks = <&rcc 5>;

            timer {
                compatible = "acme,lptimer-timer";
            };
        };

        timer@4000 {
            compatible = "acme,lptimer";
            reg = <0x4000 0x400>;
            status = "disabled";

            timer {
                compatible = "acme,lptimer-timer";
            };
        };

        flash: flash@2000 {
            reg = <0x2000 0x100>, <0x80000 0x10000>;
            reg-names = "regs", "mem";
        };

        nameless: bus-node {
        };
    };
};
"""


def regs(tmp_path, labels, config="SOC_ACME", props=(), compatible=None, dts=REGS_DTS):
    def error(message):
        return DtError(f"acme.regs.yaml: {message}")

    path, dtb = tmp_path / "r.dts", tmp_path / "r.dtb"
    path.write_text(dts)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    return dtmap.regs_header(
        fdt.load(dtb), [("SOC_ACME", labels, list(props), compatible, error)], {config}
    )


def test_regs_are_translated_through_ranges(tmp_path):
    text = regs(tmp_path, ["rcc"])
    assert "#define PBL_DT_REG_RCC 0x40001000UL" in text
    assert "#define PBL_DT_SIZE_RCC 0x400UL" in text


def test_regs_by_name(tmp_path):
    text = regs(tmp_path, [{"label": "flash", "reg": "mem"}])
    assert "#define PBL_DT_REG_FLASH_MEM 0x40080000UL" in text
    assert "#define PBL_DT_SIZE_FLASH_MEM 0x10000UL" in text
    with pytest.raises(DtError, match="no reg named 'xip'"):
        regs(tmp_path, [{"label": "flash", "reg": "xip"}])


def test_regs_props(tmp_path):
    text = regs(tmp_path, [], props=[{"label": "rcc", "prop": "acme,num-gates"}])
    assert "#define PBL_DT_PROP_RCC_ACME_NUM_GATES 12U" in text
    with pytest.raises(DtError, match="has no 'acme,missing'"):
        regs(tmp_path, [], props=[{"label": "rcc", "prop": "acme,missing"}])


def test_regs_of_the_enabled_node_of_a_compatible(tmp_path):
    text = regs(tmp_path, [], compatible="acme,lptimer-timer")
    assert "#define PBL_DT_REG_ACME_LPTIMER_TIMER 0x40003000UL" in text
    assert "#define PBL_DT_SIZE_ACME_LPTIMER_TIMER 0x400UL" in text
    assert "#define PBL_DT_IRQ_ACME_LPTIMER_TIMER 7\n" in text
    assert "#define PBL_DT_CLK_ACME_LPTIMER_TIMER 5U" in text


REGS_RESET_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    rcc: reset-controller@2000 {
        reg = <0x2000 0x400>;
        #reset-cells = <1>;
    };

    timer@3000 {
        compatible = "acme,lptimer";
        reg = <0x3000 0x400>;
        resets = <&rcc 1161>;
    };
};
"""


def test_regs_leave_out_the_clock_of_a_provider_not_enabled(tmp_path):
    for status in ("reserved", "disabled"):
        dts = REGS_CLOCK_DTS.replace("STATUS", status)
        text = regs(tmp_path, [], compatible="acme,lptimer", dts=dts)
        assert "PBL_DT_REG_ACME_LPTIMER " in text
        assert "PBL_DT_CLK_ACME_LPTIMER" not in text
    text = regs(
        tmp_path,
        [],
        compatible="acme,lptimer",
        dts=REGS_CLOCK_DTS.replace("STATUS", "okay"),
    )
    assert "#define PBL_DT_CLK_ACME_LPTIMER 3U" in text


REGS_CLOCK_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    rcc: clock-controller@2000 {
        reg = <0x2000 0x400>;
        #clock-cells = <1>;
        status = "STATUS";
    };

    timer@3000 {
        compatible = "acme,lptimer";
        reg = <0x3000 0x400>;
        clocks = <&rcc 3>;
    };
};
"""


def test_regs_of_the_reset_of_a_compatible(tmp_path):
    text = regs(tmp_path, [], compatible="acme,lptimer", dts=REGS_RESET_DTS)
    assert "#define PBL_DT_RST_ACME_LPTIMER 1161U" in text


def test_regs_of_a_compatible_need_one_enabled_node(tmp_path):
    with pytest.raises(DtError, match="0 enabled 'acme,missing' nodes"):
        regs(tmp_path, [], compatible="acme,missing")
    both = REGS_DTS.replace('status = "disabled";', "")
    with pytest.raises(DtError, match="2 enabled 'acme,lptimer' nodes"):
        regs(tmp_path, [], compatible="acme,lptimer", dts=both)


def test_regs_of_disabled_code_are_left_out(tmp_path):
    assert "PBL_DT_" not in regs(tmp_path, ["rcc"], config="OTHER")
    assert "PBL_DT_" not in dtmap.regs_header(None, [], set())


def test_regs_of_unknown_label_fail(tmp_path):
    with pytest.raises(DtError, match="no node labelled 'pmu'"):
        regs(tmp_path, ["pmu"])


def test_regs_of_node_without_reg_fail(tmp_path):
    with pytest.raises(DtError, match="bus-node has no reg"):
        regs(tmp_path, ["nameless"])


ROLES = {
    "sensor": (CLASSES["sensor"], "SENSOR"),
    "main_bus": (CLASSES["bus"], None),
    "aux_bus": (CLASSES["bus"], None),
}


def roles_c(tmp_path, chosen, config=ALL, roles=ROLES, **kwargs):
    gen = generate(tmp_path, config=config, **kwargs)
    return dtmap.roles_source(gen, roles, chosen, set(config))


def test_roles_point_at_their_device(tmp_path):
    source = roles_c(tmp_path, {"sensor": "sensor", "main_bus": "bus"})
    assert "#include <pbl/devicetree/devices.h>" in source
    assert "#include <sensor.h>" in source
    assert "const struct sensor *const SENSOR = &dt_sensor;" in source
    assert "const struct bus *const MAIN_BUS = &dt_bus;" in source


def test_roles_take_symbols_of_c_devices(tmp_path):
    chosen = {"sensor": {"symbol": "HOST_SENSOR", "include": "host/sensor.h"}}
    source = roles_c(tmp_path, chosen)
    assert "#include <host/sensor.h>" in source
    assert "const struct sensor *const SENSOR = HOST_SENSOR;" in source


def test_roles_of_disabled_symbols_are_left_out(tmp_path):
    source = roles_c(tmp_path, {"sensor": "sensor"}, config=("CTRL", "PINCTRL", "BUS"))
    assert "SENSOR" not in source


def test_roles_without_a_symbol_need_no_driver(tmp_path):
    source = roles_c(tmp_path, {"main_bus": "bus"}, config=("CTRL", "PINCTRL"))
    assert "MAIN_BUS" not in source


def test_needed_role_without_a_device_fails(tmp_path):
    with pytest.raises(DtError, match="role 'sensor' has no device, and CONFIG_SENSOR"):
        roles_c(tmp_path, {})


def test_needed_role_without_a_driver_fails(tmp_path):
    with pytest.raises(DtError, match="'sensor' has no driver, and CONFIG_SENSOR"):
        roles_c(tmp_path, {"sensor": "sensor"}, sensor='status = "disabled";')


def test_role_of_another_class_fails(tmp_path):
    with pytest.raises(DtError, match="'bus' is no sensor"):
        roles_c(tmp_path, {"sensor": "bus"})


def test_unknown_role_fails(tmp_path):
    with pytest.raises(DtError, match="unknown role 'gyro'"):
        roles_c(tmp_path, {"gyro": "sensor", "sensor": "sensor"})


def test_unknown_label_fails(tmp_path):
    with pytest.raises(DtError, match="no node is labelled 'nope'"):
        roles_c(tmp_path, {"sensor": "nope"})


def test_roles_follow_other_labels(tmp_path):
    chosen = {"sensor": "sensor", "aux_bus": "abus"}
    source = roles_c(tmp_path, chosen, dts=DTS + "abus: &bus { };\n")
    assert "const struct bus *const AUX_BUS = &dt_abus;" in source


def test_roles_files_of_a_core(tmp_path):
    paths = dtmap.role_files(tmp_path, "kit", "b", tmp_path / "app", core="m4")
    names = [path.relative_to(tmp_path).as_posix() for path in paths]
    assert names == [
        "boards/kit/roles.yml",
        "boards/kit/roles.b.yml",
        "boards/kit/roles.m4.yml",
        "app/roles.yml",
        "app/boards/kit.roles.yml",
        "app/boards/kit_m4.roles.yml",
    ]


def test_roles_files_of_a_core_and_variant(tmp_path):
    paths = dtmap.role_files(
        tmp_path, "kit", None, tmp_path / "app", core="m4", variant="r2"
    )
    names = [path.relative_to(tmp_path).as_posix() for path in paths]
    assert names == [
        "boards/kit/roles.yml",
        "boards/kit/roles.m4.yml",
        "boards/kit/roles.r2.yml",
        "boards/kit/roles.m4_r2.yml",
        "app/roles.yml",
        "app/boards/kit.roles.yml",
        "app/boards/kit_m4.roles.yml",
        "app/boards/kit_r2.roles.yml",
        "app/boards/kit_m4_r2.roles.yml",
    ]


@pytest.mark.parametrize(
    "files, revision, core, variant, found",
    [
        (["kit.dts", "kit_m4.dts"], None, "m4", None, "kit_m4.dts"),
        (["kit.dts", "kit_m4.dts"], None, None, None, "kit.dts"),
        (["kit_b.dts", "kit_m4.dts", "kit_b_m4.dts"], "b", "m4", None, "kit_b_m4.dts"),
        (["kit_b.dts", "kit_m4.dts"], "b", "m4", None, "kit_m4.dts"),
        (["kit_m7.dts"], None, "m4", None, None),
        (["kit_m4.dts", "kit_m4_r2.dts"], None, "m4", "r2", "kit_m4_r2.dts"),
        (["kit_m4.dts", "kit_r2.dts"], None, "m4", "r2", "kit_m4.dts"),
        (["kit_b_m4.dts", "kit_m4_r2.dts"], "b", "m4", "r2", "kit_m4_r2.dts"),
        (["kit.dts", "kit_wasm.dts"], None, None, "wasm", "kit_wasm.dts"),
    ],
)
def test_tree_of_a_core(tmp_path, files, revision, core, variant, found):
    board = tmp_path / "boards" / "kit"
    board.mkdir(parents=True)
    for name in files:
        (board / name).write_text("/dts-v1/;\n/ { };\n")
    dts = dtmap.find_dts(tmp_path, "kit", revision, core, variant)
    assert (dts.name if dts else None) == found


def test_overlays_of_a_core(tmp_path):
    paths = dtmap.overlay_files("kit", tmp_path, "m4")
    assert [path.name for path in paths] == [
        "app.overlay",
        "kit.overlay",
        "kit_m4.overlay",
    ]


def test_overlays_of_a_core_and_variant(tmp_path):
    paths = dtmap.overlay_files("kit", tmp_path, "m4", "r2")
    assert [path.name for path in paths] == [
        "app.overlay",
        "kit.overlay",
        "kit_m4.overlay",
        "kit_r2.overlay",
        "kit_m4_r2.overlay",
    ]


def test_later_roles_files_override(tmp_path):
    board = tmp_path / "board.yml"
    board.write_text("sensor: sensor\nmain_bus: bus\naux_bus: bus\n")
    app = tmp_path / "app.yml"
    app.write_text("main_bus: other\naux_bus: null\n")
    roles = dtmap.merge_roles([board, tmp_path / "missing.yml", app])
    assert roles == {"sensor": "sensor", "main_bus": "other"}


@pytest.mark.parametrize(
    "text, message",
    [
        ("- sensor\n", "not a mapping"),
        ("sensor: 3\n", "is not a label or a symbol"),
        ("sensor: {include: a.h}\n", "missing \\['symbol'\\]"),
        ("sensor: {symbol: A, other: 1}\n", "unknown \\['other'\\]"),
    ],
)
def test_bad_roles_files_are_rejected(tmp_path, text, message):
    path = tmp_path / "roles.yml"
    path.write_text(text)
    with pytest.raises(DtError, match=message):
        dtmap.merge_roles([path])


def test_roles_of_the_classes():
    roles = dtmap.load_roles(dtmap.load_classes(REPO))
    assert roles["accel"][1] == "SENSOR_ACCEL"
    assert roles["console_uart"][1] is None


def test_role_in_two_classes_fails():
    classes = {
        "a": {**CLASSES["bus"], "roles": {"main_bus": None}},
        "b": {**CLASSES["sensor"], "roles": {"main_bus": None}},
    }
    with pytest.raises(DtError, match="role 'main_bus' is in classes bus and sensor"):
        dtmap.load_roles(classes)


def test_overlays_change_the_tree(tmp_path):
    dtc()
    if shutil.which("cc") is None:
        pytest.skip("needs cc")
    dts = tmp_path / "board.dts"
    dts.write_text(DTS % {"bus": "", "sensor": ""})
    overlay = tmp_path / "app.overlay"
    overlay.write_text('&sensor {\n    status = "disabled";\n};\n')
    dtb, sources = dtmap.compile_dts(dts, "cc", [], tmp_path / "out", [overlay])
    sensor = next(n for n in fdt.load(dtb).nodes() if "sensor" in n.labels)
    assert not sensor.status_okay
    assert str(overlay) in sources
    assert not any(src.endswith("board.overlaid.dts") for src in sources)


IO_CHANNEL_CLASSES = {
    **GRAPH_CLASSES,
    "adc": {
        "class": "adc",
        "type": "struct adc",
        "include": "adc.h",
        "provides": {"io-channel": "ADC_CHANNEL(&{sym}, {0})"},
    },
    "input": {"class": "input", "type": "struct input", "include": "input.h"},
}

IO_CHANNEL_SPECS = {
    "acme,adc": {
        "compatible": "acme,adc",
        "config": "ADC",
        "class": "adc",
        "define": "ADC_DEFINE",
        "args": [{"reg": 0}],
    },
    "acme,keys": {
        "compatible": "acme,keys",
        "config": "KEYS",
        "class": "input",
        "define": "KEYS_DEFINE",
        "args": [{"io-channel": "buttons"}],
    },
}

IO_CHANNEL_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    adc: adc@1000 {
        compatible = "acme,adc";
        reg = <0x1000 0x100>;
        #io-channel-cells = <1>;
    };

    keys {
        compatible = "acme,keys";
        %(keys)s
    };
};
"""


def generate_with(tmp_path, text, specs, classes):
    path, dtb = tmp_path / "t.dts", tmp_path / "t.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {name: dtmap.Spec(name, data, classes) for name, data in specs.items()}
    gen = dtmap.Generator(fdt.load(dtb), loaded, {s["config"] for s in specs.values()})
    gen.run()
    return gen


def test_io_channels(tmp_path):
    keys = 'io-channels = <&adc 7>, <&adc 6>;\n        io-channel-names = "other", "buttons";'
    gen = generate_with(
        tmp_path, IO_CHANNEL_DTS % {"keys": keys}, IO_CHANNEL_SPECS, IO_CHANNEL_CLASSES
    )
    assert "KEYS_DEFINE(dt_node_keys, ADC_CHANNEL(&dt_adc, 6));" in body(gen)
    assert "PBL_DEVICE_DEPS_DEFINE(dt_node_keys, &dt_adc.dev);" in depends(gen)


@pytest.mark.parametrize(
    "keys, message",
    [
        (
            'io-channels = <&adc 7>;\n        io-channel-names = "other";',
            "no 'buttons' in",
        ),
        (
            'io-channels = <&adc 7>;\n        io-channel-names = "other", "buttons";',
            "no io-channel 1",
        ),
    ],
)
def test_bad_io_channels_fail(tmp_path, keys, message):
    with pytest.raises(DtError, match=message):
        generate_with(
            tmp_path,
            IO_CHANNEL_DTS % {"keys": keys},
            IO_CHANNEL_SPECS,
            IO_CHANNEL_CLASSES,
        )


BLOCK_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    timer@2000 {
        reg = <0x2000 0x400>;

        pwm: pwm {
            #pwm-cells = <3>;
        };
    };

    vref: regulator {
        regulator-min-microvolt = <3300000>;
    };

    adc@3000 {
        reg = <0x3000 0x400>;
        vref-supply = <&vref>;
        #address-cells = <1>;
        #size-cells = <0>;

        adc: adc@100 {
            reg = <0x100>;
            #io-channel-cells = <1>;
        };
    };

    sense0: amplifier-0 {
        #io-channel-cells = <0>;
        io-channels = <&adc 4>;
        sense-resistor-micro-ohms = <330000>;
    };

    sense1: amplifier-1 {
        #io-channel-cells = <0>;
        io-channels = <&adc 9>;
        sense-resistor-micro-ohms = <220000>;
    };

    stage {
        compatible = "acme,stage";
        pwms = <&pwm 0 50000 0>, <&pwm 1 50000 0>;
        io-channels = <&sense0>, <&sense1>;
    };
};
"""


def test_blocks_and_cells_of_functions_pointed_at(tmp_path):
    specs = {
        "acme,stage": {
            "compatible": "acme,stage",
            "config": "STAGE",
            "class": "input",
            "define": "STAGE_DEFINE",
            "args": [
                {"reg": 0, "of": ["pwms", ".."]},
                {"reg": 0, "of": ["io-channels", "io-channels", ".."]},
                {"prop": "reg", "of": ["io-channels", "io-channels"]},
                {"cell": 0, "of": "pwms", "entry": 1},
                {"cell": 0, "of": ["io-channels", "io-channels"], "entry": 1},
                {"prop": "sense-resistor-micro-ohms", "of": "io-channels", "entry": 1},
                {
                    "prop": "regulator-min-microvolt",
                    "of": ["io-channels", "io-channels", "..", "vref-supply"],
                },
            ],
        },
    }
    gen = generate_with(tmp_path, BLOCK_DTS, specs, IO_CHANNEL_CLASSES)
    assert (
        "STAGE_DEFINE(dt_node_stage, 0x2000, 0x3000, 256, 1, 9, 220000, 3300000);"
        in body(gen)
    )


@pytest.mark.parametrize(
    "arg, message",
    [
        ({"cell": 0}, "needs 'of'"),
    ],
)
def test_bad_block_args_fail(arg, message):
    data = {
        "compatible": "acme,stage",
        "config": "STAGE",
        "class": "input",
        "define": "STAGE_DEFINE",
        "args": [arg],
    }
    with pytest.raises(DtError, match=message):
        dtmap.Spec("acme,stage", data, IO_CHANNEL_CLASSES)


NVMEM_CLASSES = {
    **GRAPH_CLASSES,
    "nvmem": {
        "class": "nvmem",
        "type": "struct nvmem",
        "include": "nvmem.h",
        "provides": {"nvmem-cell": "NVMEM_CELL(&{sym}, {0}, {1})"},
    },
    "adc": {"class": "adc", "type": "struct adc", "include": "adc.h"},
}

NVMEM_SPECS = {
    "acme,efuse": {
        "compatible": "acme,efuse",
        "config": "EFUSE",
        "class": "nvmem",
        "define": "EFUSE_DEFINE",
        "args": [{"reg": 0}],
    },
    "acme,adc": {
        "compatible": "acme,adc",
        "config": "ADC",
        "class": "adc",
        "define": "ADC_DEFINE",
        "args": [{"nvmem-cell": "calibration"}],
    },
}

NVMEM_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    efuse: efuse@1000 {
        compatible = "acme,efuse";
        reg = <0x1000 0x100>;

        nvmem-layout {
            compatible = "fixed-layout";
            #address-cells = <1>;
            #size-cells = <1>;

            id: id@0 {
                reg = <0x0 0x8>;
            };

            cal: calibration@24 {
                reg = <%(cal)s>;
            };
        };
    };

    adc@2000 {
        compatible = "acme,adc";
        reg = <0x2000 0x100>;
        nvmem-cells = <&id>, <&cal>;
        nvmem-cell-names = %(names)s;
    };
};
"""


def test_nvmem_cells(tmp_path):
    text = NVMEM_DTS % {"cal": "0x24 0x8", "names": '"id", "calibration"'}
    gen = generate_with(tmp_path, text, NVMEM_SPECS, NVMEM_CLASSES)
    assert "ADC_DEFINE(dt_node_adc_2000, NVMEM_CELL(&dt_efuse, 36, 8));" in body(gen)
    assert "PBL_DEVICE_DEPS_DEFINE(dt_node_adc_2000, &dt_efuse.dev);" in depends(gen)


@pytest.mark.parametrize(
    "cal, names, message",
    [
        ("0x24 0x8", '"id", "other"', "no 'calibration' in"),
        ("0x24", '"id", "calibration"', "'reg' must be one offset and size"),
    ],
)
def test_bad_nvmem_cells_fail(tmp_path, cal, names, message):
    with pytest.raises(DtError, match=message):
        generate_with(
            tmp_path,
            NVMEM_DTS % {"cal": cal, "names": names},
            NVMEM_SPECS,
            NVMEM_CLASSES,
        )


OWN_CELL_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    efuse: efuse@1000 {
        compatible = "acme,efuse";
        reg = <0x1000 0x100>;

        nvmem-layout {
            compatible = "fixed-layout";
            #address-cells = <1>;
            #size-cells = <1>;

            %(cell)s@8 {
                reg = <0x8 0x10>;
            };
        };
    };
};
"""

OWN_CELL_SPECS = [
    NVMEM_SPECS["acme,efuse"],
    {
        "compatible": "acme,efuse",
        "config": "SOCINFO",
        "class": "socinfo",
        "symbol": "{sym}_socinfo",
        "define": "SOCINFO_DEFINE",
        "args": [{"nvmem-cell": True, "child": "nvmem-layout/unique-id"}],
    },
]

OWN_CELL_CLASSES = {
    **NVMEM_CLASSES,
    "socinfo": {"class": "socinfo", "type": "struct socinfo", "include": "socinfo.h"},
}


def own_cell_generate(tmp_path, cell):
    path, dtb = tmp_path / "t.dts", tmp_path / "t.dtb"
    path.write_text(OWN_CELL_DTS % {"cell": cell})
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    group = [
        dtmap.Spec(f"s{i}", s, OWN_CELL_CLASSES) for i, s in enumerate(OWN_CELL_SPECS)
    ]
    for s in group:
        s.file = f"acme_efuse_{s.classes[0]}"
    gen = dtmap.Generator(fdt.load(dtb), {"acme,efuse": group}, {"EFUSE", "SOCINFO"})
    gen.run()
    return gen


def test_nvmem_cell_of_the_node_itself(tmp_path):
    gen = own_cell_generate(tmp_path, "unique-id")
    assert (
        "SOCINFO_DEFINE(dt_efuse_socinfo, NVMEM_CELL(&dt_efuse, 8, 16));"
        in instances(gen, "acme_efuse_socinfo")
    )
    assert "EFUSE_DEFINE(dt_efuse, 0x1000);" in instances(gen, "acme_efuse_nvmem")


def test_nvmem_cell_of_the_node_itself_missing(tmp_path):
    with pytest.raises(DtError, match="nvmem-cell"):
        own_cell_generate(tmp_path, "other")


NEXUS_DTS = """
/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    ctrl: ctrl@1000 {
        compatible = "acme,ctrl";
        reg = <0x1000 0x100>;
        #clock-cells = <1>;
        #interrupt-cells = <2>;
        interrupt-controller;
    };
    gpio: gpio@2000 {
        compatible = "acme,gpio";
        reg = <0x2000 0x100>;
        gpio-controller;
        #gpio-cells = <2>;
    };
    conn: connector {
        #address-cells = <0>;
        #gpio-cells = <2>;
        gpio-map-mask = <0xffffffff 0x0>;
        gpio-map-pass-thru = <0x0 0xffffffff>;
        gpio-map = <0 0 &gpio 43 0>, <1 0 &gpio 7 0>;
        #interrupt-cells = <2>;
        interrupt-map = <1 2 &ctrl 6 2>;
    };
    dev@3000 {
        compatible = "acme,dev";
        reg = <0x3000 0x100>;
        interrupt-parent = <&conn>;
        interrupts = <%(irq)s>;
        reset-gpios = <&conn 1 1>, <&conn 0 0>;
    };
};
"""

NEXUS_CLASSES = {
    **CLASSES,
    "intc": {**CLASSES["intc"], "provides": {"irq": "IRQ(&{sym}, {0}, {1})"}},
    "dev": {"class": "dev", "type": "struct dev", "include": "dev.h"},
}

NEXUS_SPECS = {
    "acme,ctrl": SPECS["acme,ctrl"],
    "acme,gpio": {
        "compatible": "acme,gpio",
        "config": "GPIO",
        "class": "gpio",
        "symbol": "acme_gpio",
    },
    "acme,dev": {
        "compatible": "acme,dev",
        "config": "DEV",
        "class": "dev",
        "define": "DEV_DEFINE",
        "args": [{"irq": 0}, {"gpio": "reset", "all": True}],
    },
}


def test_nexus_maps_gpios_and_interrupts(tmp_path):
    gen = generate_with(
        tmp_path, NEXUS_DTS % {"irq": "1 2"}, NEXUS_SPECS, NEXUS_CLASSES
    )
    assert (
        "DEV_DEFINE(dt_node_dev_3000, IRQ(&acme_intc, 6, 2), PIN(&acme_gpio, 7, 1), "
        "PIN(&acme_gpio, 43, 0));" in body(gen)
    )


def test_nexus_without_a_mapping_fails(tmp_path):
    with pytest.raises(DtError, match=r"'interrupt-map' does not map <1 1>"):
        generate_with(tmp_path, NEXUS_DTS % {"irq": "1 1"}, NEXUS_SPECS, NEXUS_CLASSES)


def test_interrupt_nexus_needs_no_unit_address(tmp_path):
    text = (NEXUS_DTS % {"irq": "1 2"}).replace(
        "#address-cells = <0>;\n        #gpio", "#gpio"
    )
    with pytest.raises(DtError, match="takes #address-cells = <0>"):
        generate_with(tmp_path, text, NEXUS_SPECS, NEXUS_CLASSES)


def addon_tree(tmp_path, connector="acme,conn"):
    dtc()
    if shutil.which("cc") is None:
        pytest.skip("needs cc")
    board = tmp_path / "boards" / "board"
    board.mkdir(parents=True)
    (board / "board.dts").write_text(
        (DTS % {"bus": "", "sensor": 'status = "disabled";'}).replace(
            "    bus: bus@2000 {",
            f'    conn: connector {{\n        compatible = "{connector}";\n    }};\n'
            "    bus: bus@2000 {",
        )
    )
    (board / "roles.yml").write_text("main_bus: bus\n")
    addon = tmp_path / "boards" / "addons" / "module"
    (addon / "boards").mkdir(parents=True)
    (addon / "addon.yml").write_text("connectors:\n  - acme,conn\n")
    (addon / "module.overlay").write_text('&sensor {\n    status = "okay";\n};\n')
    (addon / "boards" / "board.overlay").write_text(
        '&sensor {\n    mount-matrix = "1";\n};\n'
    )
    (addon / "roles.yml").write_text("accel: sensor\n")
    return tmp_path


def test_addons_overlay_the_tree_and_give_roles(tmp_path):
    srcdir = addon_tree(tmp_path)
    assert dtmap.available_addons(srcdir) == ["module"]
    dtb, _, deps = dtmap.configure(
        srcdir, tmp_path / "build", "board", None, "cc", None, ["module"]
    )
    sensor = next(n for n in fdt.load(dtb).nodes() if "sensor" in n.labels)
    assert sensor.status_okay
    assert sensor.strings("mount-matrix") == ["1"]
    assert str(srcdir / "boards" / "addons" / "module" / "addon.yml") in deps
    roles = yaml.safe_load(
        (tmp_path / "build" / "devicetree" / dtmap.ROLES_FILE).read_text()
    )
    assert roles == {"main_bus": "bus", "accel": "sensor"}


def test_addons_need_their_connectors(tmp_path):
    srcdir = addon_tree(tmp_path, connector="acme,other")
    with pytest.raises(
        DtError, match="add-on module needs a acme,conn connector: board has none"
    ):
        dtmap.configure(
            srcdir, tmp_path / "build", "board", None, "cc", None, ["module"]
        )


def test_unknown_addons_fail(tmp_path):
    srcdir = addon_tree(tmp_path)
    with pytest.raises(DtError, match="no add-on 'missing'"):
        dtmap.configure(
            srcdir, tmp_path / "build", "board", None, "cc", None, ["missing"]
        )


MBOX_DTS = """
/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    mb1: mailbox@1000 {
        compatible = "acme,mailbox";
        reg = <0x1000 0x100>;
        #mbox-cells = <1>;
    };
    mb2: mailbox@2000 {
        compatible = "acme,mailbox";
        reg = <0x2000 0x100>;
        #mbox-cells = <1>;
    };
    cpu-a {
        mboxes = <&mb1 0>, <&mb2 1>;
    };
    cpu-b {
        mboxes = <&mb1 3>;
    };
    cpu-c {
        mboxes = <&mb2 7>;
        status = "disabled";
    };
};
"""

MBOX_CLASSES = {
    **CLASSES,
    "mbox": {
        "class": "mbox",
        "type": "struct mbox",
        "include": "mbox.h",
        "provides": {"mbox": "CHAN(&{sym}, {0})"},
    },
}


def test_consumers_size_a_provider(tmp_path):
    path, dtb = tmp_path / "m.dts", tmp_path / "m.dtb"
    path.write_text(MBOX_DTS)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    spec = {
        "compatible": "acme,mailbox",
        "config": "MBOX",
        "class": "mbox",
        "define": "MBOX_DEFINE",
        "args": [{"reg": 0}, {"consumers": "mboxes", "default": "1"}],
    }
    specs = {"acme,mailbox": dtmap.Spec("acme,mailbox", spec, MBOX_CLASSES)}
    gen = dtmap.Generator(fdt.load(dtb), specs, {"MBOX"})
    gen.run()
    out = instances(gen, "acme_mailbox")
    assert "MBOX_DEFINE(dt_mb1, 0x1000, 4);" in out
    assert "MBOX_DEFINE(dt_mb2, 0x2000, 2);" in out


HWLOCK_DTS = """
/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    hsem: hwspinlock@1000 {
        compatible = "acme,hwspinlock";
        reg = <0x1000 0x100>;
        #hwlock-cells = <1>;
    };
    pinctrl@2000 {
        compatible = "acme,pinctrl";
        reg = <0x2000 0x100>;
        #address-cells = <1>;
        #size-cells = <1>;
        hwlocks = <&hsem 2>;
        gpio@2000 {
            compatible = "acme,gpio";
            reg = <0x2000 0x40>;
        };
    };
    pinctrl@3000 {
        compatible = "acme,pinctrl";
        reg = <0x3000 0x100>;
    };
};
"""


def test_hwlocks_of_a_node_and_of_its_parent(tmp_path):
    path, dtb = tmp_path / "h.dts", tmp_path / "h.dtb"
    path.write_text(HWLOCK_DTS)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    classes = {
        **CLASSES,
        "hwspinlock": {
            "class": "hwspinlock",
            "type": "struct hwspinlock",
            "include": "hwspinlock.h",
            "provides": {"hwlock": "HWLOCK(&{sym}, {0})"},
        },
    }
    raw = {
        "acme,hwspinlock": {
            "compatible": "acme,hwspinlock",
            "config": "HWLOCK",
            "class": "hwspinlock",
            "define": "HWLOCK_DEFINE",
            "args": [{"reg": 0}],
        },
        "acme,pinctrl": {
            "compatible": "acme,pinctrl",
            "config": "PINCTRL",
            "class": "pinctrl",
            "define": "PINCTRL_DEFINE",
            "args": [{"reg": 0}, {"hwlock": 0, "default": "NONE"}],
        },
        "acme,gpio": {
            "compatible": "acme,gpio",
            "config": "GPIO",
            "class": "gpio",
            "define": "GPIO_DEFINE",
            "args": [{"reg": 0}, {"hwlock": 0, "up": True, "default": "NONE"}],
        },
    }
    specs = {name: dtmap.Spec(name, data, classes) for name, data in raw.items()}
    gen = dtmap.Generator(fdt.load(dtb), specs, {"HWLOCK", "PINCTRL", "GPIO"})
    gen.run()
    out = instances(gen, "acme_pinctrl")
    assert "PINCTRL_DEFINE(dt_node_pinctrl_2000, 0x2000, HWLOCK(&dt_hsem, 2));" in out
    assert "PBL_DEVICE_DEPS_DEFINE(dt_node_pinctrl_2000, &dt_hsem.dev);" in depends(gen)
    assert "PINCTRL_DEFINE(dt_node_pinctrl_3000, 0x3000, NONE);" in out
    assert (
        "GPIO_DEFINE(dt_node_pinctrl_2000_gpio_2000, 0x2000, HWLOCK(&dt_hsem, 2));"
        in instances(gen, "acme_gpio")
    )


DMA_DTS = """
/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;
    soc {
        compatible = "simple-bus";
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;
        dma-ranges = <0x20000000 0x20000000 0x40000000>,
                     <0x60000000 0x10000000 0x10000000>;
        dma1: dma@1000 {
            compatible = "acme,dma";
            reg = <0x1000 0x100>;
        };
    };
    dma2: dma@2000 {
        compatible = "acme,dma";
        reg = <0x2000 0x100>;
    };
};
"""


def dma_generate(tmp_path, text=DMA_DTS):
    path, dtb = tmp_path / "d.dts", tmp_path / "d.dtb"
    path.write_text(text)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    spec = {
        "compatible": "acme,dma",
        "config": "DMA",
        "class": "sensor",
        "define": "DMA_DEFINE",
        "args": [{"reg": 0}, {"dma-window": True, "default": "{}"}],
    }
    specs = {"acme,dma": dtmap.Spec("acme,dma", spec, CLASSES)}
    gen = dtmap.Generator(fdt.load(dtb), specs, {"DMA"})
    gen.run()
    return instances(gen, "acme_dma")


def test_dma_window_from_the_bus(tmp_path):
    out = dma_generate(tmp_path)
    window = "PBL_DMA_WINDOW(0x10000000, 0x60000000, 0x10000000)"
    assert f"DMA_DEFINE(dt_dma1, 0x1000, {window});" in out
    assert "DMA_DEFINE(dt_dma2, 0x2000, {});" in out


def test_dma_window_must_be_one(tmp_path):
    text = DMA_DTS.replace(
        "<0x60000000 0x10000000 0x10000000>;",
        "<0x60000000 0x10000000 0x10000000>, <0x70000000 0x0 0x1000>;",
    )
    with pytest.raises(DtError, match="more than one dma-ranges window"):
        dma_generate(tmp_path, text)


KCONFIG_MEMORY_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    sram0: memory@20000000 {
        device_type = "memory";
        reg = <0x20000000 0x80000>;
    };

    reserved-memory {
        #address-cells = <1>;
        #size-cells = <1>;
        ranges;

        retained: memory@20000000 {
            reg = <0x20000000 0x100>;
            no-map;
        };

        ipc: memory@2007fc00 {
            reg = <0x2007fc00 0x400>;
            no-map;
        };

        unused: memory@2007f000 {
            reg = <0x2007f000 0x100>;
            status = "disabled";
        };
    };

    soc {
        #address-cells = <1>;
        #size-cells = <1>;
        ranges = <0x0 0x40000000 0x10000>;

        rcc: clock-controller@1000 {
            reg = <0x1000 0x100>, <0x2000 0x40>;
        };
    };
};
"""


def test_kconfig_functions_read_regs_and_free_memory(tmp_path, monkeypatch):
    import kconfigfunctions

    path = tmp_path / "board.dts"
    path.write_text(KCONFIG_MEMORY_DTS)
    subprocess.run(
        [
            dtc(),
            "-@",
            "-q",
            "-I",
            "dts",
            "-O",
            "dtb",
            "-o",
            str(tmp_path / "board.dtb"),
            str(path),
        ],
        check=True,
    )
    monkeypatch.setenv("DT_BUILD_DIR", str(tmp_path))
    kconfigfunctions._tree.cache_clear()
    k = kconfigfunctions
    assert k.dt_has_nodelabel(None, None, "rcc") == "y"
    assert k.dt_has_nodelabel(None, None, "nope") == "n"
    assert k.dt_nodelabel_reg_addr(None, None, "rcc") == "0x40001000"
    assert k.dt_nodelabel_reg_addr(None, None, "rcc", "1") == "0x40002000"
    assert k.dt_nodelabel_reg_size(None, None, "rcc", "1") == "0x40"
    assert k.dt_nodelabel_reg_addr(None, None, "rcc", "2") == "0x0"
    assert k.dt_nodelabel_reg_addr(None, None, "nope") == "0x0"
    assert k.dt_memory_free_addr(None, None, "sram0") == "0x20000100"
    assert k.dt_memory_free_size(None, None, "sram0") == "0x7fb00"
    monkeypatch.setenv("DT_BUILD_DIR", str(tmp_path / "none"))
    assert k.dt_has_nodelabel(None, None, "rcc") == "n"
    assert k.dt_memory_free_size(None, None, "sram0") == "0x0"


NEEDS_DTS = """/dts-v1/;
/ {
    #address-cells = <1>;
    #size-cells = <1>;

    efuse: efuse@1000 {
        compatible = "acme,efuse";
        reg = <0x1000 0x100>;
    };

    mac: ethernet@2000 {
        compatible = "acme,mac";
        reg = <0x2000 0x100>;
    };
};
"""

NEEDS_SPECS = {
    "acme,efuse": {
        "compatible": "acme,efuse",
        "config": "SOCINFO",
        "class": "socinfo",
        "define": "SOCINFO_DEFINE",
        "args": [{"name": True}],
    },
    "acme,mac": {
        "compatible": "acme,mac",
        "config": "MAC",
        "class": "eth",
        "define": "MAC_DEFINE",
        "args": [{"name": True}],
    },
}

NEEDS_CLASSES = {
    "socinfo": {
        "class": "socinfo",
        "type": "struct socinfo",
        "include": "socinfo.h",
        "roles": {"socinfo": "SOCINFO"},
    },
    "eth": {
        "class": "eth",
        "type": "struct eth",
        "include": "eth.h",
        "needs": ["socinfo"],
    },
}


def needs_generate(tmp_path, chosen, config=("SOCINFO", "MAC"), classes=NEEDS_CLASSES):
    path, dtb = tmp_path / "t.dts", tmp_path / "t.dtb"
    path.write_text(NEEDS_DTS)
    subprocess.run(
        [dtc(), "-@", "-q", "-I", "dts", "-O", "dtb", "-o", str(dtb), str(path)],
        check=True,
    )
    loaded = {
        name: dtmap.Spec(name, data, classes) for name, data in NEEDS_SPECS.items()
    }
    gen = dtmap.Generator(
        fdt.load(dtb), loaded, set(config), dtmap.load_roles(classes), chosen
    )
    gen.run()
    return gen


def test_class_needs_the_device_of_a_role(tmp_path):
    gen = needs_generate(tmp_path, {"socinfo": "efuse"})
    assert "PBL_DEVICE_DEPENDS_LIST(dt_mac, &dt_mac.dev);" in instances(gen, "acme_mac")
    assert depends(gen) == ["PBL_DEVICE_DEPS_DEFINE(dt_mac, &dt_efuse.dev);"]
    assert "#include <socinfo.h>" in gen.deps_source()
    assert gen.needs["&dt_mac.dev"] == ["&dt_efuse.dev"]


def test_class_needs_no_role_the_board_leaves_out(tmp_path):
    gen = needs_generate(tmp_path, {})
    assert "PBL_DEVICE_DEPENDS" not in instances(gen, "acme_mac")


def test_class_needs_no_role_whose_symbol_is_disabled(tmp_path):
    gen = needs_generate(tmp_path, {"socinfo": "efuse"}, config=("MAC",))
    assert "PBL_DEVICE_DEPENDS" not in instances(gen, "acme_mac")


def test_class_needs_a_known_role(tmp_path):
    classes = {**NEEDS_CLASSES, "eth": {**NEEDS_CLASSES["eth"], "needs": ["other"]}}
    with pytest.raises(DtError, match="unknown role 'other'"):
        needs_generate(tmp_path, {}, classes=classes)


def test_class_needs_a_list_of_roles(tmp_path):
    with pytest.raises(DtError, match="needs: not a list of roles"):
        dtmap.load_class("eth.class.yaml", {**NEEDS_CLASSES["eth"], "needs": "socinfo"})
