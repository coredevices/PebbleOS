# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Apps built with the app SDK, and installing them as a phone does."""

import json
import zipfile


class AppBundle:
    """An app bundle (.pbb): every binary of an app, with its resources."""

    def __init__(self, path):
        self.path = path
        with zipfile.ZipFile(path) as bundle:
            self.info = json.loads(bundle.read("appinfo.json"))
            self.binaries = json.loads(bundle.read("bundle.json"))["binaries"]

    @property
    def name(self):
        return self.info["shortName"]

    def binary(self, abi):
        """The flexible binary compiled for ``abi``, or None."""
        for binary in self.binaries:
            platform = binary["platform"]
            if platform["abi"] == abi and platform.get("flexible"):
                return binary
        return None

    def make_pbw(self, abi, platform, path):
        """Write the pbw a watch of ``platform`` running ``abi`` is sent, as
        the app store does out of the bundle. Returns ``path``, or None when
        the bundle has no binary for the ABI."""
        binary = self.binary(abi)
        if binary is None:
            return None
        directory = binary["directory"]
        resources = binary.get("resourcesDirectory", directory)
        with zipfile.ZipFile(self.path) as bundle, zipfile.ZipFile(path, "w") as pbw:
            pbw.writestr("appinfo.json", bundle.read("appinfo.json"))
            manifest = json.loads(bundle.read(f"{directory}/manifest.json"))
            for name in bundle.namelist():
                if name.startswith(f"{directory}/") and not name.endswith(
                    "manifest.json"
                ):
                    pbw.writestr(
                        f"{platform}/{name.split('/', 1)[1]}", bundle.read(name)
                    )
            if "resources" in binary:
                pack = binary["resources"]
                # Its own directory's were copied with the rest
                if resources != directory:
                    pbw.writestr(
                        f"{platform}/{pack}", bundle.read(f"{resources}/{pack}")
                    )
                shared = json.loads(bundle.read(f"{resources}/manifest.json"))
                manifest.setdefault("resources", shared["resources"])
            pbw.writestr(f"{platform}/manifest.json", json.dumps(manifest))
        return path


def install_app(pebble, pbw):
    """Send the app in ``pbw`` to the watch, which starts it."""
    from libpebble2.services.install import AppInstaller

    AppInstaller(pebble, str(pbw)).install()
