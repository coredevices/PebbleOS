# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""Hooks the plugin of a test root implements, for what the harness does
differently with the application that root tests."""

import pluggy

hookspec = pluggy.HookspecMarker("pytest")


@hookspec
def pytest_pbl_device_ready(device):
    """``device`` booted and answers, e.g. to close what its application
    shows at boot."""


@hookspec(firstresult=True)
def pytest_pbl_confirm_pairing(device):
    """Accept the pairing request ``device`` shows; True once done."""


@hookspec
def pytest_pbl_device_failure(device, results_dir):
    """A test using ``device`` failed: leave what tells why in
    ``results_dir``."""
