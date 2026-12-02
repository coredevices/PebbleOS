# SPDX-FileCopyrightText: 2026 Core Devices LLC
# SPDX-License-Identifier: Apache-2.0

"""The Classic link of the hands-free sample."""

import pytest

pytestmark = pytest.mark.application("samples/third_party/nimble/hfp_hf")


def test_connectable(dut):
    dut.wait_for_log(r"hfp_hf: connectable over Classic", 10)
