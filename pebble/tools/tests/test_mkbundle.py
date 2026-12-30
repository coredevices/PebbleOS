# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

import json
import os
import sys
import tempfile
import unittest
import zipfile

# Allow us to run even if not at the `tools` directory.
root_dir = os.path.abspath(os.path.join(os.path.dirname(__file__), os.pardir))
sys.path.insert(0, root_dir)

import mkbundle


class TestMakeWatchappBundle(unittest.TestCase):
    def setUp(self):
        self.dir = tempfile.TemporaryDirectory()
        self.appinfo = self._write("appinfo.json", json.dumps({"uuid": "x"}))
        self.outfile = os.path.join(self.dir.name, "out.pbw")

    def tearDown(self):
        self.dir.cleanup()

    def _write(self, name, content):
        path = os.path.join(self.dir.name, name.replace("/", "_"))
        with open(path, "w") as f:
            f.write(content)
        return path

    def test_plugin_only_bundle_has_no_manifest(self):
        script = self._write("plugin.js", "// plugin")
        mkbundle.make_watchapp_bundle(
            timestamp=0,
            appinfo=self.appinfo,
            binaries=[],
            js=[],
            outfile=self.outfile,
            named_files={"src/plugin/index.js": script},
        )
        with zipfile.ZipFile(self.outfile) as z:
            # A manifest.json at the root would read as an aplite build.
            self.assertEqual(
                sorted(z.namelist()), ["appinfo.json", "src/plugin/index.js"]
            )
            self.assertEqual(z.read("src/plugin/index.js"), b"// plugin")

    def test_named_files_keep_their_paths(self):
        page = self._write("config.html", "<html></html>")
        script = self._write("plugin.js", "// plugin")
        mkbundle.make_watchapp_bundle(
            timestamp=0,
            appinfo=self.appinfo,
            binaries=[],
            js=[],
            outfile=self.outfile,
            named_files={"config.html": page, "src/plugin/index.js": script},
        )
        with zipfile.ZipFile(self.outfile) as z:
            self.assertIn("config.html", z.namelist())
            self.assertIn("src/plugin/index.js", z.namelist())

    def test_binary_manifest_describes_its_platform(self):
        app = self._write("pebble-app.bin", "app")
        resources = self._write("app_resources.pbpack", "resources")
        platform = {"name": "emery", "display": {"width": 200, "height": 228}}
        binary = {
            "watchapp": app,
            "resources": resources,
            "worker_bin": None,
            "layouts": None,
            "sdk_version": {"major": 5, "minor": 86},
        }
        mkbundle.make_watchapp_bundle(
            timestamp=0,
            appinfo=self.appinfo,
            binaries=[
                dict(binary, subfolder="emery", platform=platform),
                dict(binary, subfolder="basalt"),
            ],
            js=[],
            outfile=self.outfile,
        )
        with zipfile.ZipFile(self.outfile) as z:
            self.assertEqual(
                json.loads(z.read("emery/manifest.json"))["platform"], platform
            )
            self.assertNotIn("platform", json.loads(z.read("basalt/manifest.json")))

    def test_an_app_bundle_lists_its_binaries(self):
        app = self._write("pebble-app.bin", "app")
        worker = self._write("pebble-worker.bin", "worker")
        resources = self._write("app_resources.pbpack", "resources")
        pack = self._write("app_resources~200w.pbpack", "larger")
        flexible = {"name": "any", "flexible": True, "display": {"shape": "any"}}
        binary = {
            "watchapp": app,
            "resources": resources,
            "worker_bin": None,
            "layouts": None,
            "sdk_version": {"major": 5, "minor": 119},
        }
        packs = [{"file": pack, "minWidth": 200, "minHeight": 0, "color": True}]
        mkbundle.make_watchapp_bundle(
            timestamp=0,
            appinfo=self.appinfo,
            binaries=[
                dict(
                    binary,
                    subfolder="any",
                    platform=flexible,
                    resource_packs=packs,
                    worker_bin=worker,
                ),
                dict(binary, subfolder="basalt"),
            ],
            js=[],
            outfile=self.outfile,
            index=True,
        )
        with zipfile.ZipFile(self.outfile) as z:
            index = json.loads(z.read("bundle.json"))
            # The directories are what they are in a pbw.
            self.assertIn("any/manifest.json", z.namelist())
        self.assertEqual(
            index,
            {
                "formatVersion": 1,
                "binaries": [
                    {
                        "directory": "any",
                        "platform": flexible,
                        "worker": True,
                        "resources": "app_resources.pbpack",
                        "resourcePacks": [
                            {
                                "name": "app_resources~200w.pbpack",
                                "minWidth": 200,
                                "minHeight": 0,
                                "color": True,
                            }
                        ],
                    },
                    {"directory": "basalt", "resources": "app_resources.pbpack"},
                ],
            },
        )

    def test_a_binary_for_another_abi_shares_resources(self):
        app = self._write("pebble-app.bin", "app")
        other = self._write("other.bin", "the same for another ABI")
        resources = self._write("app_resources.pbpack", "resources")
        pack = self._write("app_resources~200w.pbpack", "larger")
        binary = {
            "worker_bin": None,
            "layouts": None,
            "sdk_version": {"major": 5, "minor": 119},
        }
        mkbundle.make_watchapp_bundle(
            timestamp=0,
            appinfo=self.appinfo,
            binaries=[
                dict(
                    binary,
                    watchapp=app,
                    subfolder="any",
                    platform={"name": "any", "abi": "armv7m"},
                    resources=resources,
                    resource_packs=[{"file": pack, "minWidth": 200, "minHeight": 0}],
                ),
                dict(
                    binary,
                    watchapp=other,
                    subfolder="any.rv32imc",
                    platform={"name": "any.rv32imc", "abi": "rv32imc"},
                    resources=None,
                    resources_directory="any",
                ),
            ],
            js=[],
            outfile=self.outfile,
            index=True,
        )
        with zipfile.ZipFile(self.outfile) as z:
            index = json.loads(z.read("bundle.json"))
            manifest = json.loads(z.read("any.rv32imc/manifest.json"))
            names = z.namelist()
        # No copy of the resources.
        self.assertEqual(
            [n for n in names if n.startswith("any.rv32imc/")],
            ["any.rv32imc/other.bin", "any.rv32imc/manifest.json"],
        )
        self.assertEqual(manifest["resourcesDirectory"], "any")
        self.assertNotIn("resources", manifest)
        # Listed as those of the directory they are in.
        packs = [{"name": "app_resources~200w.pbpack", "minWidth": 200, "minHeight": 0}]
        self.assertEqual(
            index["binaries"][1],
            {
                "directory": "any.rv32imc",
                "platform": {"name": "any.rv32imc", "abi": "rv32imc"},
                "resourcesDirectory": "any",
                "resources": "app_resources.pbpack",
                "resourcePacks": packs,
            },
        )
        self.assertEqual(index["binaries"][0]["resourcePacks"], packs)
        self.assertNotIn("resourcesDirectory", index["binaries"][0])

    def test_a_pbw_has_no_index(self):
        app = self._write("pebble-app.bin", "app")
        resources = self._write("app_resources.pbpack", "resources")
        mkbundle.make_watchapp_bundle(
            timestamp=0,
            appinfo=self.appinfo,
            binaries=[
                {
                    "watchapp": app,
                    "resources": resources,
                    "worker_bin": None,
                    "layouts": None,
                    "sdk_version": {"major": 5, "minor": 86},
                    "subfolder": "emery",
                }
            ],
            js=[],
            outfile=self.outfile,
        )
        with zipfile.ZipFile(self.outfile) as z:
            self.assertNotIn("bundle.json", z.namelist())

    def test_nothing_to_bundle(self):
        with self.assertRaises(RuntimeError):
            mkbundle.make_watchapp_bundle(
                timestamp=0,
                appinfo=self.appinfo,
                binaries=[],
                js=[],
                outfile=self.outfile,
            )

    def test_missing_named_file(self):
        with self.assertRaises(mkbundle.MissingFileException):
            mkbundle.make_watchapp_bundle(
                timestamp=0,
                appinfo=self.appinfo,
                binaries=[],
                js=[],
                outfile=self.outfile,
                named_files={"plugin.js": os.path.join(self.dir.name, "nope.js")},
            )


if __name__ == "__main__":
    unittest.main()
